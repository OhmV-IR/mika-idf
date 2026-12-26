#pragma once
#include <Wire.h> 

#define I2C_SCL_PIN       10
#define I2C_SDA_PIN       11

// False if the bus could not be started
bool I2C_Init(void);

// Safe from any task. Always use these instead of Wire, which mixes up reads from two tasks.
// Both return false on success. After a failed read, Reg_data is unchanged.
// Pass report as false to print nothing about a failed read, when the caller reads often and reports failures itself.
bool I2C_Read(uint8_t Driver_addr, uint8_t Reg_addr, uint8_t *Reg_data, uint32_t Length, bool report = true);
bool I2C_Write(uint8_t Driver_addr, uint8_t Reg_addr, const uint8_t *Reg_data, uint32_t Length);