#include "I2C_Driver.h"

#include <mutex>

// Wire has its own lock, but releases it before the received bytes are fetched from its buffer, so
// two tasks reading at once can get each other's bytes. This one is held for the whole transfer.
static std::mutex s_mutex;
static bool s_ready = false;  // Without it, Wire would keep its own lock forever after a failed start

bool I2C_Init(void) {
  s_ready = Wire.begin( I2C_SDA_PIN, I2C_SCL_PIN);
  return s_ready;
}


bool I2C_Read(uint8_t Driver_addr, uint8_t Reg_addr, uint8_t *Reg_data, uint32_t Length, bool report)
{
  std::lock_guard<std::mutex> lock(s_mutex);
  if (!s_ready)
    return -1;
  Wire.beginTransmission(Driver_addr);
  Wire.write(Reg_addr); 
  if ( Wire.endTransmission(true) || Wire.requestFrom(Driver_addr, Length) != Length){
    if (report)
      printf("The I2C transmission fails. - I2C Read\r\n");
    return -1;
  }
  for (int i = 0; i < Length; i++) {
    *Reg_data++ = Wire.read();
  }
  return 0;
}
bool I2C_Write(uint8_t Driver_addr, uint8_t Reg_addr, const uint8_t *Reg_data, uint32_t Length)
{
  std::lock_guard<std::mutex> lock(s_mutex);
  if (!s_ready)
    return -1;
  Wire.beginTransmission(Driver_addr);
  Wire.write(Reg_addr);       
  for (int i = 0; i < Length; i++) {
    Wire.write(*Reg_data++);
  }
  if ( Wire.endTransmission(true))
  {
    printf("The I2C transmission fails. - I2C Write\r\n");
    return -1;
  }
  return 0;
}