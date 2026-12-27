#pragma once
#include <string>

// For development: lets tools/bench/bench.py test the board over USB. Only with CONFIG_BENCH. Both are for UsbCommands.cpp

// Runs a request, which starts with #, and answers it. See BenchLogic.h
void Bench_Run(const std::string& line);

// Sends the events that happened since the last time, if the PC asked for them
void Bench_SendEvents();
