#ifndef BLK_H
#define BLK_H
#include <stdint.h>

#define SECTOR_SIZE 512

enum { BLK_NONE, BLK_ATA, BLK_RAM };

int         blk_init(void);                    /* 사용할 장치 종류를 돌려준다 */
int         blk_type(void);
const char *blk_name(void);
uint32_t    blk_sectors(void);
int         blk_read(uint32_t lba, uint32_t count, void *buf);         /* 0=성공 */
int         blk_write(uint32_t lba, uint32_t count, const void *buf);
#endif
