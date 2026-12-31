#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "protocol.h"

#define BOOTLOADER
#define HZ 100
#define SD_DMA_CH 4
#define SD_TIMEOUT (HZ / 2)
#define SD_CTL_START (1u << 7)
#define DMA_CTL(n) dma_control
#define DMA_MODE(n) dma_mode
#define DMA_SRC(n) dma_src
#define DMA_DST(n) dma_dst
#define DMA_LEN(n) dma_len
#define DMA_MODE_SD0_READ 1
#define DMA_MODE_SD0_WRITE 2
#define SD_DAT 3
#define atj_dma_addr(p) 0
static uint32_t dma_control, dma_mode, dma_src, dma_dst, dma_len, DMA_IRQPD;
static uint32_t SD_CMD, SD_ARG, SD_EN, SD_CTL, SD_BLKSZ, SD_BLKNUM;
#define TIME_BEFORE(a,b) ((a) < (b))
#define TIME_AFTER(a,b) ((a) > (b))
#define USEC_TIMER 0
#define SD_RSPBUF(i) rsp[i]
static long current_tick;
static uint32_t SD_STATE, rsp[2];
static void yield(void) { ++current_tick; }
static void sleep(int ticks) { current_tick += ticks; }
static void udelay(int us) { (void)us; }
static void sd_trace(uint32_t a, uint32_t b) { (void)a; (void)b; }

enum { RCA = 0x12340000, READY = (SD_TRAN << 9) | SD_R1_READY_FOR_DATA };
static unsigned polls, probes, resets, busy, missed;
static uint32_t status, poll_error, probe_error, reset_error, count_status;

static int sd_wait_ctl(void)
{
    assert(SD_CTL & SD_CTL_START);
    SD_CTL &= ~SD_CTL_START;
    dma_control = 0;
    SD_STATE = 0;
    uint32_t result = 0;
    switch (SD_CMD)
    {
    case SD_SEND_RELATIVE_ADDR: result = RCA; break;
    case SD_SET_BLOCK_COUNT: result = count_status; break;
    case SD_SEND_STATUS:
        assert(SD_ARG == RCA);
        assert(++polls <= HZ + 1);
        SD_STATE = poll_error;
        result = polls <= busy ? SD_PRG << 9 : status;
        break;
    case SD_GO_IDLE_STATE:
        ++resets;
        SD_STATE = reset_error;
        break;
    case SD_SEND_IF_COND:
        assert(SD_ARG == 0x1aa);
        SD_STATE = ++probes <= missed ? probe_error : 0;
        result = 0x1aa;
        break;
    }
    rsp[0] = result << 8;
    rsp[1] = result >> 24;
    return 0;
}

#include "driver.h"

static int send(unsigned op)
{
    struct sdmmc_host_command cmd = {
        .command = op, .flags = SDMMC_RESP_SHORT, .argument = 0x1aa,
    };
    if (op == 24 || op == 25)
        cmd.flags |= SDMMC_DATA_WRITE;
    if (op == 18)
        cmd.flags |= SDMMC_DATA_READ;
    if (op == 12)
        cmd.flags |= SDMMC_RESP_BUSY;
    struct sdmmc_host_response resp;
    int rc = sd_submit_command(NULL, &cmd, &resp);
    if (op == 8 && !rc)
        assert(resp.data[0] == 0x1aa);
    return rc;
}

static void write_test(int path, int expected)
{
    polls = 0;
    if (path == 0)
        assert(send(24) == expected);
    else
    {
        count_status = path == 1 ? 0 : SD_R1_ILLEGAL_COMMAND;
        if (path != 3)
            assert(send(23) == 0);
        if (path == 1)
            assert(send(25) == expected);
        else
        {
            assert(send(25) == 0 && polls == 0);
            assert(send(12) == expected);
        }
    }
    assert(polls > 0);
}

int main(void)
{
    assert(send(3) == 0);
    for (int path = 0; path < 4; ++path)
    {
        status = READY;
        busy = 2;
        write_test(path, 0);
        assert(polls == 3);
        busy = 0;
        status = READY | SD_R1_ERROR;
        write_test(path, SDMMC_STATUS_ERROR);
        status = SD_R1_READY_FOR_DATA | (SD_PRG << 9);
        write_test(path, SDMMC_STATUS_TIMEOUT);
        assert(polls == HZ);
        status = READY;
        poll_error = 0x8000;
        write_test(path, SDMMC_STATUS_TIMEOUT);
        poll_error = 1;
        write_test(path, SDMMC_STATUS_INVALID_CRC);
        poll_error = 0;
    }
    polls = 0;
    assert(send(18) == 0 && send(12) == 0 && polls == 0);
    count_status = SD_R1_ERROR;
    assert(send(23) == SDMMC_STATUS_ERROR);

    assert(send(8) == 0 && probes == 1 && resets == 0);
    probes = resets = 0;
    probe_error = 0x10;
    missed = 2;
    assert(send(8) == 0 && probes == 3 && resets == 2);
    probes = resets = 0;
    probe_error = 0x8000;
    missed = 10;
    assert(send(8) == SDMMC_STATUS_TIMEOUT && probes == 4 && resets == 3);
    probes = resets = 0;
    probe_error = 0x11;
    assert(send(8) == SDMMC_STATUS_INVALID_CRC && probes == 1 && resets == 0);
    probe_error = reset_error = 0x8000;
    assert(send(8) == SDMMC_STATUS_ERROR && resets == 1);
    puts("YM03 SD write completion and interface probe tests passed");
}
