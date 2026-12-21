/********************************** (C) COPYRIGHT *******************************
 * File Name          : ch32v20x_it.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2023/12/29
 * Description        : Main Interrupt Service Routines.
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#include "ch32v20x_it.h"

/* 故障通道实现在 C++ 侧，这里只做 C 声明，不包含 C++ 头 */
extern void Fault_Panic (unsigned int code, unsigned long line);

void NMI_Handler(void) __attribute__((interrupt()));
void HardFault_Handler(void) __attribute__((interrupt()));

/*********************************************************************
 * @fn      NMI_Handler
 *
 * @brief   不可屏蔽异常，通常是硬件/时钟问题。走故障通道留痕，然后停机。
 */
void NMI_Handler(void)
{
    Fault_Panic (13u, (unsigned long) __LINE__);   /* 13 = Fault::Nmi */
    while (1)
    {
    }
}

/*********************************************************************
 * @fn      HardFault_Handler
 *
 * @brief   访存/指令异常。旧版是直接 NVIC_SystemReset()，等于静默重启，
 *          现场全丢；现在先进故障通道打码和行号。
 */
void HardFault_Handler(void)
{
    Fault_Panic (12u, (unsigned long) __LINE__);   /* 12 = Fault::HardFault */
    while (1)
    {
    }
}