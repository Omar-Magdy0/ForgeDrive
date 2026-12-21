#include "Usbxch.h"    
#include "System.h"
#include "Drv.h"
#include <string.h>
#include "usbd_core.h"
#include "usbd_desc.h"
#include "usbd_xch.h"



/* ===========================================================================
 * Public API
 * =========================================================================== */
static USBD_HandleTypeDef hUsbDeviceFS;
static void Usbxch_StartTx(FdUsbxchHandle *h);
extern PCD_HandleTypeDef hpcd;
static USBD_XCH_HandleTypeDef s_usbxch;

{% for inst in usbxch.instances %}
void {{inst.name}}_DeviceInit()
{
    if (USBD_Init(&hUsbDeviceFS, &XCH_Desc, DEVICE_FS) != USBD_OK)
    {
      Error_Handler();
    }
    // Class and interface registration
    if (USBD_RegisterClass(&hUsbDeviceFS, &USBD_XCH) != USBD_OK)
    {
      Error_Handler();
    }
    if (USBD_Start(&hUsbDeviceFS) != USBD_OK)
    {
      Error_Handler();
    }
}

uint8_t {{inst.name}}_txBuf[{{inst.tx_bufsize}}];
uint8_t {{inst.name}}_rxBuf[{{inst.rx_bufsize}}];
FdUsbxchHandle {{inst.name}};

void FdUsbxch_{{inst.name}}_Init(FdUsbxchHandle *h)
{
    /* --- Clear the handle --- */
    memset(h, 0, sizeof(*h));
    /* --- Initialise ring buffers --- */
    FdCRing_Init(&h->tx, {{inst.name}}_txBuf, sizeof({{inst.name}}_txBuf));
    FdCRing_Init(&h->rx, {{inst.name}}_rxBuf, sizeof({{inst.name}}_rxBuf));
    s_usbxch.ctx = h;
    hUsbDeviceFS.pClassData = (void*)&s_usbxch;
    {{inst.name}}_DeviceInit();
}

/* ---------------------------------------------------------------------------
 * Write
 * --------------------------------------------------------------------------- */
uint32_t FdUsbxch_{{inst.name}}_Write(FdUsbxchHandle *h, const unsigned char *data, uint32_t length)
{
    void *w1, *w2;
    uint16_t c1, c2;
    if (FdCRing_WriteReserve(&h->tx, (uint16_t)length, &w1, &c1, &w2, &c2)) {
        memcpy(w1, data, c1);
        if(w2)memcpy(w2, data + c1, c2);
        FdCRing_WriteCommit(&h->tx, length);
        return length;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Write available (space left in tx buffer)
 * --------------------------------------------------------------------------- */
uint32_t FdUsbxch_{{inst.name}}_WriteAvailable(FdUsbxchHandle *h)
{
    return (uint32_t)FdCRing_Free(&h->tx);
}

/* ---------------------------------------------------------------------------
 * Flush – trigger an IN transfer immediately if data is pending
 * --------------------------------------------------------------------------- */
uint32_t FdUsbxch_{{inst.name}}_Flush(FdUsbxchHandle *h)
{
    if (h->flags & FdUsbxchFlags_TxBusy)
        return 1; /* already in progress */

    Usbxch_StartTx(h);
    return 0;
}


/* ---------------------------------------------------------------------------
 * Clear queued data without disturbing either active USB transfer.
 * The foreground consumer must finish any ReadReserve/ReadCommit first.
 * --------------------------------------------------------------------------- */
uint32_t FdUsbxch_{{inst.name}}_Clear(FdUsbxchHandle *h)
{
    const FdDrvAtomicState irq = FdDrv_AtomicStart();
    FdAtomicU16_Store(&h->rx.tail, FdAtomicU16_Load(&h->rx.head));
    uint32_t head = FdAtomicU16_Load(&h->tx.tail);
    if (h->flags & FdUsbxchFlags_TxBusy) {
        head += h->txToRelease;
        if (head >= h->tx.capacity)
            head -= h->tx.capacity;
    }
    FdAtomicU16_Store(&h->tx.head, (uint16_t)head);
    FdDrv_AtomicEnd(irq);
    return 0;
}

bool FdUsbxch_{{inst.name}}_ReadReserve(FdUsbxchHandle *h, void** readptr1, uint16_t* cont1, void** readptr2, uint16_t* cont2)
{
    return FdCRing_ReadReserve(&h->rx, readptr1, cont1, readptr2, cont2);
}

bool FdUsbxch_{{inst.name}}_ReadCommit(FdUsbxchHandle *h, size_t len)
{
    if (len > FdCRing_Size(&h->rx))
        return false;

    FdCRing_ReadCommit(&h->rx, (uint16_t)len);
    return true;
}
/* ---------------------------------------------------------------------------
 * Read from OUT endpoint 1
 * --------------------------------------------------------------------------- */
uint32_t FdUsbxch_{{inst.name}}_Read(FdUsbxchHandle *h, unsigned char *data, uint32_t length)
{
    void *r1, *r2;
    uint16_t c1, c2;
    uint32_t total = 0;
    if (FdCRing_ReadReserve(&h->rx, &r1, &c1, &r2, &c2)) {
        uint16_t to_copy = (uint16_t)((length < (uint32_t)(c1 + c2)) ? length : (uint32_t)(c1 + c2));
        uint16_t copy_from_first = (to_copy < c1) ? to_copy : c1;
        memcpy(data, r1, copy_from_first);
        total += copy_from_first;
        if (total < length && r2) {
            uint16_t rem = (uint16_t)(length - total);
            uint16_t copy_from_second = (rem < c2) ? rem : c2;
            memcpy(data + copy_from_first, r2, copy_from_second);
            total += copy_from_second;
        }
        FdCRing_ReadCommit(&h->rx, (uint16_t)total);
    }
    return total;
}

/* ---------------------------------------------------------------------------
 * Read available (occupied bytes in RX ring)
 * --------------------------------------------------------------------------- */
uint32_t FdUsbxch_{{inst.name}}_ReadAvailable(FdUsbxchHandle *h)
{
    uint16_t occ = FdCRing_Size(&h->rx);
    return occ;
}

/* ---------------------------------------------------------------------------
 * Connected status – true when VBUS present and SET_CONFIGURATION received
 * --------------------------------------------------------------------------- */
bool FdUsbxch_{{inst.name}}_Connected(FdUsbxchHandle *h)
{
    (void)h;
    return hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED;
}

/* ---------------------------------------------------------------------------
 * Update – periodic housekeeping (call from main/super-loop)
 * --------------------------------------------------------------------------- */
void FdUsbxch_{{inst.name}}_Update(FdUsbxchHandle *h)
{
    /* Start IN transfer for EP1 if data is pending */
    if (!(h->flags & FdUsbxchFlags_TxBusy) && FdCRing_Size(&h->tx) > 0)
        Usbxch_StartTx(h);
}
{% endfor %}
/* ===========================================================================
 * Internal helpers
 * =========================================================================== */

/* Called from the serialized USB callback or with interrupts masked. */
static void Usbxch_TryTx(FdUsbxchHandle *h)
{
    void *r1, *r2;
    uint16_t n1, n2;
    if ((h->flags & FdUsbxchFlags_Configured) &&
        !(h->flags & FdUsbxchFlags_TxBusy) &&
        FdCRing_ReadReserve(&h->tx, &r1, &n1, &r2, &n2)) {
        h->txToRelease = n1;
        h->flags |= FdUsbxchFlags_TxBusy;

        if (USBD_XCH_Transmit(&hUsbDeviceFS, r1, n1) != USBD_OK) {
            h->txToRelease = 0;
            h->flags &= ~FdUsbxchFlags_TxBusy;
        }
    }
}

static void Usbxch_StartTx(FdUsbxchHandle *h)
{
    const FdDrvAtomicState irq = FdDrv_AtomicStart();
    Usbxch_TryTx(h);
    FdDrv_AtomicEnd(irq);
}

void USBD_XCH_SetConfigured(void *ctx, uint8_t configured)
{
    FdUsbxchHandle *h = ctx;
    /* Reset/deconfiguration cancels endpoint ownership. Keep unconfirmed
     * bytes queued for the next Update or Flush after configuration. */
    h->txToRelease = 0;
    h->rxToRelease = 0;
    h->flags = configured ? FdUsbxchFlags_Configured : FdUsbxchFlags_None;
}

void USBD_XCH_GetRxStorage(void *ctx, uint8_t **ptr, uint16_t *size)
{
    FdUsbxchHandle *h = ctx;
    void *r1, *r2;
    uint16_t c1, c2;
    uint16_t fs = FdCRing_Free(&h->rx);

    if (fs == 0U) {
        *ptr = NULL;
        *size = 0U;
        return;
    }

    if (!FdCRing_WriteReserve(&h->rx, fs, &r1, &c1, &r2, &c2)) {
        *ptr = NULL;
        *size = 0U;
        return;
    }

    *ptr = r1;
    *size = c1;
}

void USBD_XCH_RxComplete(void *ctx, uint8_t *rx_buf, uint16_t size)
{
    FdUsbxchHandle *h = ctx;
    FdCRing_WriteCommit(&h->rx, size);
}

void USBD_XCH_TxComplete(void *ctx)
{
    FdUsbxchHandle *h = ctx;
    if (!(h->flags & FdUsbxchFlags_TxBusy))
        return;

    FdCRing_ReadCommit(&h->tx, h->txToRelease);
    h->txToRelease = 0;
    h->flags &= ~FdUsbxchFlags_TxBusy;
    Usbxch_TryTx(h);
}
