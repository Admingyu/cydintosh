/*
 * Raw block-device backed Mac floppy image stored in the "disk" partition.
 *
 * This used to be a LittleFS file ("disk.img"). LittleFS is copy-on-write
 * with a CTZ skip list, so changing an early block of a large file rewrites
 * the whole file. The Mac writes the HFS volume header/catalog at boot, which
 * duplicated the 800K image and filled the partition immediately.
 *
 * Instead the image is stored raw at offset 0 of the partition and writes go
 * through a small 4K-block write-back cache. Random 512-byte sector writes
 * only touch the blocks that actually changed.
 *
 * Flash the image with:
 *   esptool ... write-flash 0x230000 data/disk.img
 */

#include "disc.h"
#include "disc_lfs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"

#include <string.h>

static const char *TAG = "disc_raw";

#define DISK_IMAGE_SIZE 819200
#define BLOCK_SIZE      4096
#define CACHE_BLOCKS    4

typedef struct {
    uint32_t block;
    bool dirty;
    uint8_t data[BLOCK_SIZE];
} cache_block_t;

static const esp_partition_t *disk_part = NULL;
static cache_block_t *cache = NULL;
static int next_slot = 0;
static bool initialised = false;

static int cache_find(uint32_t block) {
    if (!cache)
        return -1;
    for (int i = 0; i < CACHE_BLOCKS; i++) {
        if (cache[i].block == block)
            return i;
    }
    return -1;
}

static int flush_slot(int slot) {
    if (!cache[slot].dirty)
        return 0;

    uint32_t addr = cache[slot].block * BLOCK_SIZE;
    esp_err_t err = esp_partition_erase_range(disk_part, addr, BLOCK_SIZE);
    if (err == ESP_OK) {
        err = esp_partition_write(disk_part, addr, cache[slot].data, BLOCK_SIZE);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "flush block %u failed: %s", (unsigned)cache[slot].block,
                 esp_err_to_name(err));
        return -1;
    }
    cache[slot].dirty = false;
    return 0;
}

static int cache_get(uint32_t block, bool load) {
    int slot = cache_find(block);
    if (slot >= 0)
        return slot;

    // Find an unused slot first, otherwise evict round-robin.
    slot = -1;
    for (int i = 0; i < CACHE_BLOCKS; i++) {
        if (cache[i].block == UINT32_MAX) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        slot = next_slot;
        next_slot = (next_slot + 1) % CACHE_BLOCKS;
        if (flush_slot(slot) != 0)
            return -1;
    }

    cache[slot].block = block;
    cache[slot].dirty = false;
    if (load) {
        uint32_t addr = block * BLOCK_SIZE;
        if (addr + BLOCK_SIZE > disk_part->size) {
            ESP_LOGE(TAG, "block %u outside partition", (unsigned)block);
            cache[slot].block = UINT32_MAX;
            return -1;
        }
        esp_err_t err = esp_partition_read(disk_part, addr, cache[slot].data, BLOCK_SIZE);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "read block %u failed: %s", (unsigned)block, esp_err_to_name(err));
            cache[slot].block = UINT32_MAX;
            return -1;
        }
    }
    return slot;
}

int disc_lfs_init(void) {
    if (initialised)
        return 0;

    disk_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "disk");
    if (!disk_part) {
        ESP_LOGE(TAG, "disk partition not found");
        return -1;
    }
    if (disk_part->size < DISK_IMAGE_SIZE) {
        ESP_LOGE(TAG, "disk partition too small: %u < %u", (unsigned)disk_part->size,
                 DISK_IMAGE_SIZE);
        return -1;
    }

    cache = heap_caps_malloc(CACHE_BLOCKS * sizeof(cache_block_t),
                             MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!cache) {
        ESP_LOGE(TAG, "Failed to allocate disk write cache");
        return -1;
    }
    for (int i = 0; i < CACHE_BLOCKS; i++) {
        cache[i].block = UINT32_MAX;
        cache[i].dirty = false;
    }
    initialised = true;
    ESP_LOGI(TAG, "Raw disk partition at 0x%x, image size %u, cache %uKB",
             (unsigned)disk_part->address, DISK_IMAGE_SIZE,
             (unsigned)(CACHE_BLOCKS * BLOCK_SIZE / 1024));
    return 0;
}

void disc_lfs_deinit(void) {
    disc_lfs_flush();
    if (cache) {
        heap_caps_free(cache);
        cache = NULL;
    }
    disk_part = NULL;
    initialised = false;
}

static int disc_lfs_read(void *ctx, uint8_t *data, unsigned int offset, unsigned int len) {
    (void)ctx;
    if (!initialised && disc_lfs_init() != 0)
        return -1;
    if (!cache)
        return -1;

    while (len > 0) {
        uint32_t block = offset / BLOCK_SIZE;
        uint32_t block_off = offset % BLOCK_SIZE;
        uint32_t chunk = BLOCK_SIZE - block_off;
        if (chunk > len)
            chunk = len;

        int slot = cache_find(block);
        if (slot >= 0) {
            memcpy(data, cache[slot].data + block_off, chunk);
        } else {
            esp_err_t err =
                esp_partition_read(disk_part, block * BLOCK_SIZE + block_off, data, chunk);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "read off=%u len=%u failed: %s", offset, chunk,
                         esp_err_to_name(err));
                return -1;
            }
        }

        data += chunk;
        offset += chunk;
        len -= chunk;
    }
    return 0;
}

static int disc_lfs_write(void *ctx, uint8_t *data, unsigned int offset, unsigned int len) {
    (void)ctx;
    if (!initialised && disc_lfs_init() != 0)
        return -1;
    if (!cache)
        return -1;

    while (len > 0) {
        uint32_t block = offset / BLOCK_SIZE;
        uint32_t block_off = offset % BLOCK_SIZE;
        uint32_t chunk = BLOCK_SIZE - block_off;
        if (chunk > len)
            chunk = len;

        int slot = cache_get(block, true);
        if (slot < 0)
            return -1;

        memcpy(cache[slot].data + block_off, data, chunk);
        cache[slot].dirty = true;

        data += chunk;
        offset += chunk;
        len -= chunk;
    }
    return 0;
}

int disc_lfs_open(disc_descr_t *disc, const char *filename, int read_only) {
    (void)filename;
    if (!initialised && disc_lfs_init() != 0)
        return -1;

    disc->base = NULL;
    disc->size = DISK_IMAGE_SIZE;
    disc->read_only = read_only;
    disc->op_ctx = NULL;
    disc->op_read = disc_lfs_read;
    disc->op_write = read_only ? NULL : disc_lfs_write;

    ESP_LOGI(TAG, "Opened raw disk image, size=%u, ro=%d", DISK_IMAGE_SIZE, read_only);
    return 0;
}

void disc_lfs_flush(void) {
    if (!initialised || !cache)
        return;
    for (int i = 0; i < CACHE_BLOCKS; i++) {
        if (cache[i].dirty)
            flush_slot(i);
    }
}

void disc_lfs_close(disc_descr_t *disc) {
    disc_lfs_flush();
    disc->op_ctx = NULL;
}
