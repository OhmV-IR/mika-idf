#include "TCA9554PWR.h"

#include <mutex>

// What the output and configuration registers should hold, starting at their power-on values.
// Changes start from these copies, never from a register read: another task using Wire can replace
// the byte before it is fetched, and a failed read returns 0xFF. Either would change the other pins.
static uint8_t s_output = 0xFF;
static uint8_t s_config = 0xFF;
static std::mutex s_mutex;                                // Held while changing a copy and writing it to the chip

/*****************************************************  Operation register REG   ****************************************************/   
static uint8_t Read_REG(uint8_t REG)                      // Read the value of the TCA9554PWR register REG
{
  Wire.beginTransmission(TCA9554_ADDRESS);                
  Wire.write(REG);                                        
  uint8_t result = Wire.endTransmission();               
  if (result != 0) {                                     
    printf("Data Transfer Failure !!!\r\n");
  }
  Wire.requestFrom(TCA9554_ADDRESS, 1);                   
  uint8_t bitsStatus = Wire.read();                        
  return bitsStatus;                                     
}
static uint8_t Write_REG(uint8_t REG,uint8_t Data)       // Write Data to the REG register of the TCA9554PWR
{
  Wire.beginTransmission(TCA9554_ADDRESS);                
  Wire.write(REG);                                        
  Wire.write(Data);                                       
  uint8_t result = Wire.endTransmission();                  
  if (result != 0) {    
    printf("Data write failure!!!\r\n");
    return -1;
  }
  return 0;                                             
}
// Change the bits in Mask to those in Value, leaving the other pins as they are
static uint8_t Update_REG(uint8_t REG,uint8_t &Copy,uint8_t Mask,uint8_t Value)
{
  std::lock_guard<std::mutex> lock(s_mutex);
  Copy = (Copy & ~Mask) | (Value & Mask);
  return Write_REG(REG,Copy);
}
static bool Pin_Valid(uint8_t Pin)
{
  if(Pin >= EXIO_PIN1 && Pin <= EXIO_PIN8)
    return true;
  printf("Parameter error, please enter the correct parameter!\r\n");
  return false;
}
/********************************************************** Set EXIO mode **********************************************************/       
void Mode_EXIO(uint8_t Pin,uint8_t State)                 // Set the mode of one pin without affecting the other pins. State: 0= Output mode 1= input mode   
{
  if(!Pin_Valid(Pin))
    return;
  uint8_t result = Update_REG(TCA9554_CONFIG_REG,s_config,0x01 << (Pin-1),State ? 0xFF : 0x00);
  if (result != 0) { 
    printf("I/O Configuration Failure !!!\r\n");
  }
}
void Mode_EXIOS(uint8_t PinState)                         // Set the mode of all 8 pins, bit 0 is EXIO1   
{
  uint8_t result = Update_REG(TCA9554_CONFIG_REG,s_config,0xFF,PinState);  
  if (result != 0) {   
    printf("I/O Configuration Failure !!!\r\n");
  }
}
/********************************************************** Read EXIO status **********************************************************/       
uint8_t Read_EXIO(uint8_t Pin)                            // Read the level of the TCA9554PWR Pin
{
  uint8_t inputBits = Read_REG(TCA9554_INPUT_REG);          
  uint8_t bitStatus = (inputBits >> (Pin-1)) & 0x01; 
  return bitStatus;                                  
}
uint8_t Read_EXIOS(uint8_t REG = TCA9554_INPUT_REG)       // Read the level of all pins of TCA9554PWR, the default read input level state, want to get the current IO output state, pass the parameter TCA9554_OUTPUT_REG, such as Read_EXIOS(TCA9554_OUTPUT_REG);
{
  uint8_t inputBits = Read_REG(REG);                     
  return inputBits;     
}

/********************************************************** Set the EXIO output status **********************************************************/  
void Set_EXIO(uint8_t Pin,uint8_t State)                  // Sets the level state of the Pin without affecting the other pins
{
  if(!Pin_Valid(Pin))
    return;
  uint8_t result = Update_REG(TCA9554_OUTPUT_REG,s_output,0x01 << (Pin-1),State ? 0xFF : 0x00);
  if (result != 0) {                         
    printf("Failed to set GPIO!!!\r\n");
  }
}
void Set_EXIOS(uint8_t PinState)                          // Set the level of all 8 pins, bit 0 is EXIO1
{
  uint8_t result = Update_REG(TCA9554_OUTPUT_REG,s_output,0xFF,PinState); 
  if (result != 0) {                  
    printf("Failed to set GPIO!!!\r\n");
  }
}
/********************************************************** Flip EXIO state **********************************************************/  
void Set_Toggle(uint8_t Pin)                              // Flip the output level of the TCA9554PWR Pin
{
  if(!Pin_Valid(Pin))
    return;
  std::lock_guard<std::mutex> lock(s_mutex);
  s_output ^= 0x01 << (Pin-1);
  if (Write_REG(TCA9554_OUTPUT_REG,s_output) != 0) {
    printf("Failed to set GPIO!!!\r\n");
  }
}
/********************************************************* TCA9554PWR Initializes the device ***********************************************************/  
void TCA9554PWR_Init(uint8_t PinState)                  // Set the mode of all 8 pins, bit 0 is EXIO1: 0= Output mode 1= Input mode
{                  
  Set_EXIOS(0xFF);                                      // The chip keeps its registers when only the ESP32 restarts
  Mode_EXIOS(PinState);      
}
