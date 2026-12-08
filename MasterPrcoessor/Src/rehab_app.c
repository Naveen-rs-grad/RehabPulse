#include "main.h"
#include "rehab_app.h"
#include "rehab_central.h"
#include "../../libraries/RehabPulse/src/rehab_tx.h"

extern UART_HandleTypeDef huart1,huart2;
typedef struct {
    uint8_t data[512], byte;
    volatile uint16_t head,tail;
    volatile unsigned error;
    RpTx tx;
    volatile uint16_t transmitting;
    UART_HandleTypeDef *uart;
} Port;
static Port bridge,console;
static RehabCentral central;
static int sessionMixed;
/* F411 sector 7 is reserved in all flash linker scripts. */
#define PROFILE_FLASH_ADDRESS 0x08060000u
#define PROFILE_FLASH_WORDS (128u*1024u/sizeof(uint32_t))
static RehabProfileStore profileStore;

static int writeProfileWord(size_t word,uint32_t value) {
    if (word>=PROFILE_FLASH_WORDS || HAL_FLASH_Unlock()!=HAL_OK) return 0;
    HAL_StatusTypeDef result=HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD,
        PROFILE_FLASH_ADDRESS+(uint32_t)(word*sizeof(uint32_t)),value);
    HAL_FLASH_Lock();
    /* Startup scanning/readback may have cached an erased profile slot. */
    FLASH_FlushCaches();
    return result==HAL_OK;
}
static int saveProfile(unsigned number,const RehabProfile *profile) {
    return RehabProfiles_Save(&profileStore,number,profile);
}

static int emit(int toBridge,const char *data,size_t n) {
    return rp_tx_put(toBridge ? &bridge.tx : &console.tx,data,n); //0-> rx bridge, 1-> console input
}
static void rxComplete(Port *port) {
    uint16_t next=(uint16_t)((port->head+1)%sizeof(port->data));
    if (next==port->tail) port->error=1;
    else {
        port->data[port->head]=port->byte;
        __DMB();
        port->head=next;
    }
    HAL_UART_Receive_IT(port->uart,&port->byte,1);
}
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart) {
    if (uart==bridge.uart) rxComplete(&bridge);
    else if (uart==console.uart) rxComplete(&console);
}
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *uart) {
    Port *p=uart==bridge.uart ? &bridge : uart==console.uart ? &console : 0;
    if (!p) return;
    rp_tx_pop(&p->tx,p->transmitting); p->transmitting=0;
}
void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart) {
    Port *p=uart==bridge.uart ? &bridge : uart==console.uart ? &console : 0;
    if (!p) return;
    p->error=1;
    /* No DMA: AbortReceive only disables RX interrupts and resets RX state. */
    HAL_UART_AbortReceive(uart);
    HAL_UART_Receive_IT(uart,&p->byte,1);
}
static void pumpTx(Port *p) {
    if (p->transmitting) return;
    uint16_t n=(uint16_t)rp_tx_span(&p->tx);
    if (!n) return;
    p->transmitting=n;
    if (HAL_UART_Transmit_IT(p->uart,p->tx.data+p->tx.tail,n)!=HAL_OK) p->transmitting=0;
}
static void pumpRx(Port *p,int fromBridge,uint32_t now) {
    if (p->error) {
        uint32_t primask=__get_PRIMASK(); __disable_irq();
        p->tail=p->head; p->error=0;
        __set_PRIMASK(primask);
        RpLine *line=fromBridge ? &central.bridgeLine : &central.consoleLine;
        line->used=0; line->dropping=1;  // Recover at the next physical newline.
        ++central.malformed;
        if (!fromBridge) {
            static const char message[]="ERROR,STM32,0,UART,RX_ERROR\r\n";
            emit(0,message,sizeof(message)-1);
        }
    }
    for (unsigned i=0;i<512 && p->tail!=p->head;++i) {
        uint8_t byte=p->data[p->tail];
        p->tail=(uint16_t)((p->tail+1)%sizeof(p->data));
        if (fromBridge) RehabCentral_BridgeByte(&central,byte,now);
        else {
            if (!sessionMixed) {
                /* Mix human UART arrival timing into the controller boot tag.
                   IDs are monotonic within this session. This is not authentication. */
                central.session^=DWT->CYCCNT ^ (now*2654435761u);
                if (!central.session) central.session=1;
                sessionMixed=1;
            }
            RehabCentral_ConsoleByte(&central,byte,now);
        }
    }
}
void Rehab_Init(void) {
    bridge.uart=&huart1; console.uart=&huart2;
    CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT=0; DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    RehabCentral_Init(&central,HAL_GetUIDw0()^HAL_GetUIDw1()^HAL_GetUIDw2(),emit);
    RehabProfiles_Load(&profileStore,central.profiles,
        (const volatile uint32_t *)PROFILE_FLASH_ADDRESS,PROFILE_FLASH_WORDS,writeProfileWord);
    central.saveProfile=saveProfile;
    HAL_UART_Receive_IT(&huart1,&bridge.byte,1);
    HAL_UART_Receive_IT(&huart2,&console.byte,1);
}
void Rehab_Poll(void) {
    uint32_t now=HAL_GetTick();
    RehabCentral_Poll(&central,now);
    pumpRx(&bridge,1,now); pumpRx(&console,0,now);
    pumpTx(&bridge); pumpTx(&console);
}
