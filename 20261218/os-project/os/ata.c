/* ATA PIO 드라이버 (LBA28). 인터럽트 없이 상태 레지스터를 폴링하는 가장 단순한 방식.
 * 섹터 하나(512바이트)를 포트 0x1F0 에서 256번(16비트씩) 읽고 쓰는 것이 전부다. */
#include "ata.h"
#include "io.h"

#define ATA_DATA    0x1F0
#define ATA_COUNT   0x1F2
#define ATA_LBA_LO  0x1F3
#define ATA_LBA_MID 0x1F4
#define ATA_LBA_HI  0x1F5
#define ATA_DRIVE   0x1F6
#define ATA_CMD     0x1F7        /* 쓰기: 명령, 읽기: 상태 */
#define ATA_CTRL    0x3F6

#define SR_ERR 0x01
#define SR_DRQ 0x08
#define SR_DF  0x20
#define SR_BSY 0x80

#define CMD_READ     0x20
#define CMD_WRITE    0x30
#define CMD_FLUSH    0xE7
#define CMD_IDENTIFY 0xEC

#define TIMEOUT 2000000u

/* 명령 직후 상태 레지스터가 안정되도록 약 400ns 기다린다 (대체 상태 레지스터를 4번 읽기) */
static void delay400(void) {
    for (int i = 0; i < 4; i++)
        inb(ATA_CTRL);
}

static int wait_not_busy(void) {
    for (uint32_t i = 0; i < TIMEOUT; i++)
        if (!(inb(ATA_CMD) & SR_BSY))
            return 0;
    return -1;
}

static int wait_drq(void) {
    for (uint32_t i = 0; i < TIMEOUT; i++) {
        uint8_t s = inb(ATA_CMD);
        if (s & (SR_ERR | SR_DF))
            return -1;
        if (!(s & SR_BSY) && (s & SR_DRQ))
            return 0;
    }
    return -1;
}

static void select_drive(int slave, uint32_t lba) {
    outb(ATA_DRIVE, (uint8_t)(0xE0 | (slave << 4) | ((lba >> 24) & 0x0F)));
}

int ata_identify(int slave, uint32_t *sectors) {
    outb(ATA_CTRL, 0x02);                        /* nIEN: 인터럽트 끄고 폴링만 사용 */
    outb(ATA_DRIVE, (uint8_t)(0xA0 | (slave << 4)));
    delay400();
    outb(ATA_COUNT, 0);
    outb(ATA_LBA_LO, 0);
    outb(ATA_LBA_MID, 0);
    outb(ATA_LBA_HI, 0);
    outb(ATA_CMD, CMD_IDENTIFY);

    uint8_t s = inb(ATA_CMD);
    if (s == 0 || s == 0xFF)                     /* 장치 없음 */
        return -1;
    if (wait_not_busy())
        return -1;
    if (inb(ATA_LBA_MID) || inb(ATA_LBA_HI))     /* ATAPI/SATA 등은 지원하지 않음 */
        return -1;
    if (wait_drq())
        return -1;

    uint16_t id[256];
    insw(ATA_DATA, id, 256);
    uint32_t n = (uint32_t)id[60] | ((uint32_t)id[61] << 16);   /* LBA28 총 섹터 수 */
    if (n == 0)
        return -1;
    *sectors = n;
    return 0;
}

int ata_read(int slave, uint32_t lba, uint32_t count, void *buf) {
    uint8_t *p = buf;
    for (; count; count--, lba++, p += 512) {
        if (wait_not_busy())
            return -1;
        select_drive(slave, lba);
        outb(ATA_COUNT, 1);
        outb(ATA_LBA_LO, (uint8_t)lba);
        outb(ATA_LBA_MID, (uint8_t)(lba >> 8));
        outb(ATA_LBA_HI, (uint8_t)(lba >> 16));
        outb(ATA_CMD, CMD_READ);
        delay400();
        if (wait_drq())
            return -1;
        insw(ATA_DATA, p, 256);
    }
    return 0;
}

int ata_write(int slave, uint32_t lba, uint32_t count, const void *buf) {
    const uint8_t *p = buf;
    for (; count; count--, lba++, p += 512) {
        if (wait_not_busy())
            return -1;
        select_drive(slave, lba);
        outb(ATA_COUNT, 1);
        outb(ATA_LBA_LO, (uint8_t)lba);
        outb(ATA_LBA_MID, (uint8_t)(lba >> 8));
        outb(ATA_LBA_HI, (uint8_t)(lba >> 16));
        outb(ATA_CMD, CMD_WRITE);
        delay400();
        if (wait_drq())
            return -1;
        outsw(ATA_DATA, p, 256);
    }
    outb(ATA_CMD, CMD_FLUSH);                    /* 디스크 캐시를 비워 실제로 기록되게 */
    return wait_not_busy();
}
