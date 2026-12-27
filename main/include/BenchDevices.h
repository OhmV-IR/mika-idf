// The commands of Bench.cpp for the button, sound, Wi-Fi, the SD card, stored data and the clock. For Bench.cpp only.
#pragma once
#include "BenchLogic.h"

BenchAnswer Bench_Press(const BenchWords& words);
BenchAnswer Bench_Play(const BenchWords& words);
BenchAnswer Bench_Listen(const BenchWords& words);
BenchAnswer Bench_Heard(const BenchWords& words);
BenchAnswer Bench_Wifi(const BenchWords& words);
BenchAnswer Bench_File(const BenchWords& words);
BenchAnswer Bench_Card(const BenchWords& words);
BenchAnswer Bench_Secret(const BenchWords& words);
BenchAnswer Bench_Unlock(const BenchWords& words);
BenchAnswer Bench_Clock(const BenchWords& words);
