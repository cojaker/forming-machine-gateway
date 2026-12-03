#include "dac.h"

static u16 s_dac_mv = 0;       /* 当前设定电压，供读回使用 */

void dac_test_init(void)
{
    GPIO_InitTypeDef gpio_cfg;
    DAC_InitTypeDef  dac_cfg;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_DAC, ENABLE);

    /* PA4 作为 DAC 输出时，GPIO 必须配成模拟输入（不是复用推挽） */
    gpio_cfg.GPIO_Pin  = GPIO_Pin_4;
    gpio_cfg.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(GPIOA, &gpio_cfg);

    dac_cfg.DAC_Trigger        = DAC_Trigger_None;          /* 软件直接写 DR */
    dac_cfg.DAC_WaveGeneration = DAC_WaveGeneration_None;
    dac_cfg.DAC_LFSRUnmask_TriangleAmplitude = DAC_LFSRUnmask_Bit0;
    dac_cfg.DAC_OutputBuffer   = DAC_OutputBuffer_Enable;   /* 开缓冲，带负载能力强 */
    DAC_Init(DAC_Channel_1, &dac_cfg);

    DAC_SetChannel1Data(DAC_Align_12b_R, 0);
    DAC_Cmd(DAC_Channel_1, ENABLE);

    s_dac_mv = 0;
}

void dac_set_mv(u16 mv)
{
    u32 code;

    if (mv > DAC_TEST_MV_MAX)
    {
        mv = DAC_TEST_MV_MAX;
    }

    s_dac_mv = mv;

    /* mV -> 12 位码：code = mv * 4095 / 3300，用 u32 防 16 位溢出 */
    code = ((u32)mv * 4095) / DAC_TEST_MV_MAX;
    DAC_SetChannel1Data(DAC_Align_12b_R, (uint16_t)code);
}

u16 dac_get_mv(void)
{
    return s_dac_mv;
}
