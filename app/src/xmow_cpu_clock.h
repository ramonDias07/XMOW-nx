// XMOW 0.1.35 - CPU clock setting (xmow_cpu_mhz) and the clock reader the automatic handheld resolution uses.
//
// Cvar (category "XMOW", live): xmow_cpu_mhz (int, default 1785 since 0.1.36): 0 = the system's clock (the port touches nothing),
// 1224 / 1428 / 1581 / 1785 = the CPU rate set directly with clkrst (PcvModuleId_CpuBus), handheld and docked. The GPU
// and the RAM are never touched here (the official GPU boost of xmow_gpu_boost.cpp is separate).
//
// One worker pthread (std::thread throws "Function not implemented" on this toolchain), started by Sondear, ticks once a
// second. Every clkrst use is initialize / open session / call / close session / exit, per call: no session is ever
// kept open (the pcv fatal 2011-0102 of tests 41 was sessions kept open forever).
// If another tool (sys-clk / HorizonOC) keeps changing the CPU rate, the module pauses itself and leaves the clock alone.

#pragma once

#include <cstdint>

namespace xmow::cpu_clock {

// Call about every 30 frames (gow2_gpu.cpp, next to the GPU boost's Sondear). Cheap: it reads two cvars and starts the
// worker the first time xmow_cpu_mhz > 0 or xmow_escala_auto is on.
void Sondear();

// Gives the original CPU rate back (once; nothing when not set or paused). Called at exit (XmowApp::OnShutdown, and an
// atexit handler of the worker as a fallback).
void Restaurar();

// 0.1.35c: called once per presented frame from the ring thread (every Swap). Only atomics: an average of the frame
// interval (alpha 0.2) and the "need" flag (average above 1.10 x 33.33 ms). ms_cpu_main = main-thread busy time of the
// frame, 0 when not measured. xmow_cpu_mhz is a CEILING: the worker raises the CPU to it only while the need lasts.
void Fotograma(float ms_cpu_main, float ms_frame);

// true while the CPU is held at the ceiling (the menu shows "(ACTIVE)").
bool Activo();

// The GPU clock in MHz as read by the worker at its last tick; 0 = no read yet (or neither feature is on).
// 0.1.35e: this is the BASE rate (the rate read while the GPU boost is not up, or the remembered base during a GPU boost),
// so the automatic resolution never sees a boosted GPU.
uint32_t GpuMhz();

// 0.1.35e (xmow_gpu_boost_teto): true while the GPU is held at its boost ceiling / while that part is paused because
// another clock tool sets the GPU. Same mechanism as the CPU boost, independent state.
bool GpuActivo();
bool GpuPausado();

// true = another clock tool was detected and CPU CLOCK is paused (the menu shows it). Cleared when the cvar changes.
bool Pausado();

}  // namespace xmow::cpu_clock
