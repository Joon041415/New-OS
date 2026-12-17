#ifndef ATA_H
#define ATA_H
#include <stdint.h>

/* 기본 IDE 채널(포트 0x1F0)의 장치. slave: 0=마스터, 1=슬레이브. 모두 0=성공, -1=실패 */
int ata_identify(int slave, uint32_t *sectors);
int ata_read(int slave, uint32_t lba, uint32_t count, void *buf);
int ata_write(int slave, uint32_t lba, uint32_t count, const void *buf);
#endif
