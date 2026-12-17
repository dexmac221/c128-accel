/*
 kernel_game.h

 SKGAME - STARWAKE on a Sidekick64 in a C128: the Raspberry Pi runs the
 game and sends each frame's changes as the stream the C128 client reads
 from $DF00 (see kernel_game.cpp and skgame.cpp).

 It is derived from Sidekick64's kernel_georam and
 kernel_cart128 (Sidekick64, Copyright (c) 2019-2022 Carsten Dachsbacher
 <frenetic@dachsbacher.de>), which are under the GNU General Public License
 version 3, and so is this file.
*/
#ifndef _kernel_game_h
#define _kernel_game_h

// the LEDs, through the latch
#define USE_LATCH_OUTPUT

#define USE_HDMI_VIDEO

#include <circle/startup.h>
#include <circle/bcm2835.h>
#include <circle/memio.h>
#include <circle/memory.h>
#include <circle/koptions.h>
#include <circle/devicenameservice.h>
#include <circle/screen.h>
#include <circle/interrupt.h>
#include <circle/timer.h>
#include <circle/logger.h>
#include <circle/sched/scheduler.h>
#include <circle/types.h>
#include <circle/gpioclock.h>
#include <circle/gpiopin.h>
#include <circle/gpiopinfiq.h>
#include <circle/gpiomanager.h>
#include <circle/synchronize.h>
#include <circle/util.h>

#include "lowlevel_arm64.h"
#include "gpio_defs.h"
#include "latch.h"
#include "helpers.h"

CLogger	*logger;
#define FIQ_HANDLER	(this->FIQHandler)
#define FIQ_PARENT	this

class CKernelGame
{
public:
	CKernelGame( void )
		: m_CPUThrottle( CPUSpeedMaximum ),
	#ifdef USE_HDMI_VIDEO
		m_Screen( m_Options.GetWidth(), m_Options.GetHeight() ),
	#endif
		m_Timer( &m_Interrupt ),
		m_Logger( m_Options.GetLogLevel(), &m_Timer ),
		m_InputPin( PHI2, GPIOModeInput, &m_Interrupt ),
		m_EMMC( &m_Interrupt, &m_Timer, 0 )
	{
	}

	~CKernelGame( void )
	{
	}

	boolean Initialize( void )
	{
		STANDARD_SETUP_TIMER_INTERRUPT_CYCLECOUNTER_GPIO
		logger = &m_Logger;
		// the SD card, for the log (SD:SKGAME.TXT)
		sdOK = bOK && m_EMMC.Initialize();
		return bOK;
	}

	// 1: the Sidekick's own kernel was chosen (main() returns EXIT_REBOOT)
	int Run( void );

	boolean sdOK = FALSE;

private:
	static void FIQHandler( void *pParam );
	int chainBoot( void );

	// do not change this order
	CMemorySystem		m_Memory;
	CKernelOptions		m_Options;
	CDeviceNameService	m_DeviceNameService;
	CCPUThrottle		m_CPUThrottle;
#ifdef USE_HDMI_VIDEO
	CScreenDevice		m_Screen;
#endif
	CInterruptSystem	m_Interrupt;
	CTimer				m_Timer;
	CLogger				m_Logger;
	CScheduler			m_Scheduler;
	CGPIOPinFIQ			m_InputPin;
	CEMMCDevice			m_EMMC;
};

#endif
