#include "adc.h"

void adc_speed_init(void)
{
    GPIO_InitTypeDef gpio_cfg;
    ADC_InitTypeDef  adc_cfg;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC | RCC_APB2Periph_ADC1, ENABLE);

    /* ADC 时钟 = 72MHz / 6 = 12MHz（必须 <= 14MHz） */
    RCC_ADCCLKConfig(RCC_PCLK2_Div6);

    /* PC3 必须配成模拟输入，否则内部保护二极管会拉偏分压后的信号 */
    gpio_cfg.GPIO_Pin  = GPIO_Pin_3;
    gpio_cfg.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(GPIOC, &gpio_cfg);

    ADC_DeInit(ADC1);

    adc_cfg.ADC_Mode               = ADC_Mode_Independent;
    adc_cfg.ADC_ScanConvMode       = DISABLE;
    adc_cfg.ADC_ContinuousConvMode = DISABLE;
    adc_cfg.ADC_ExternalTrigConv   = ADC_ExternalTrigConv_None;
    adc_cfg.ADC_DataAlign          = ADC_DataAlign_Right;
    adc_cfg.ADC_NbrOfChannel       = 1;
    ADC_Init(ADC1, &adc_cfg);

    /* 通道 13，序列第 1 个，采样 55.5 周期 */
    ADC_RegularChannelConfig(ADC1, ADC_Channel_13, 1, ADC_SampleTime_55Cycles5);

    ADC_Cmd(ADC1, ENABLE);

    /* 校准：先复位校准寄存器，再启动校准，两步都必须等完成 */
    ADC_ResetCalibration(ADC1);
    while (ADC_GetResetCalibrationStatus(ADC1) == SET)
    {
    }

    ADC_StartCalibration(ADC1);
    while (ADC_GetCalibrationStatus(ADC1) == SET)
    {
    }
}

u16 adc_read_raw(void)
{
    u32 wait = 0;

    ADC_SoftwareStartConvCmd(ADC1, ENABLE);

    /* 加计数上限：ADC 时钟没起来时不至于死等在这里 */
    while (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET)
    {
        if (++wait > 100000)
        {
            return 0;
        }
    }

    /* 读 DR 会同时清 EOC 标志 */
    return ADC_GetConversionValue(ADC1);
}
