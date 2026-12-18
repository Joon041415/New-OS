/* 파일시스템이 보는 "디스크". 섹터 번호로 읽고 쓰기만 하면 된다.
 *  - ATA 기본 채널의 슬레이브(두 번째 디스크)가 있으면 그것을 쓴다. (재부팅해도 유지됨)
 *    마스터는 이 OS를 부팅한 디스크이므로 건드리지 않는다.
 *  - 없으면 메모리 위에 RAM 디스크를 만든다. (재부팅하면 사라짐) */
#include "blk.h"
#include "ata.h"
#include "pmm.h"
#include "string.h"

#define RAM_FRAMES 64                  /* 256KB */

static int backend = BLK_NONE;
static uint32_t nsectors;
static uint8_t *ram;

int blk_init(void) {
    uint32_t n;
    if (ata_identify(1, &n) == 0) {
        backend = BLK_ATA;
        nsectors = n;
        return backend;
    }

    uint32_t base = pmm_alloc_contiguous(RAM_FRAMES);
    if (!base) {
        backend = BLK_NONE;
        return backend;
    }
    ram = (uint8_t *)base;
    memset(ram, 0, RAM_FRAMES * FRAME_SIZE);
    nsectors = RAM_FRAMES * FRAME_SIZE / SECTOR_SIZE;
    backend = BLK_RAM;
    return backend;
}

int blk_type(void) { return backend; }
uint32_t blk_sectors(void) { return nsectors; }

const char *blk_name(void) {
    switch (backend) {
    case BLK_ATA: return "ATA disk (primary slave)";
    case BLK_RAM: return "RAM disk (lost on reboot)";
    default:      return "none";
    }
}

int blk_read(uint32_t lba, uint32_t count, void *buf) {
    if (backend == BLK_NONE || lba + count > nsectors)
        return -1;
    if (backend == BLK_ATA)
        return ata_read(1, lba, count, buf);
    memcpy(buf, ram + lba * SECTOR_SIZE, count * SECTOR_SIZE);
    return 0;
}

int blk_write(uint32_t lba, uint32_t count, const void *buf) {
    if (backend == BLK_NONE || lba + count > nsectors)
        return -1;
    if (backend == BLK_ATA)
        return ata_write(1, lba, count, buf);
    memcpy(ram + lba * SECTOR_SIZE, buf, count * SECTOR_SIZE);
    return 0;
}
