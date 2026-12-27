#include "RTC_PCF85063.h"

#include <chrono>

static uint8_t decToBcd(int val);
static int bcdToDec(uint8_t val);

// In the chip's spare byte, which loses its contents together with the time. It tells that the time is UTC, and not what
// other firmware left there
static const uint8_t SET_BY_US = 0xA5;
static const uint8_t SET_WITH_NO_ZONE = 0x5A;  // As SET_BY_US, but the time is what the user's clock showed, not UTC

static bool isBcd(uint8_t val)
{
	return (val & 0x0F) <= 9 && (val >> 4) <= 9;
}

RtcResult PCF85063_Read_Time(time_t *utc, bool *no_zone)
{
	using namespace std::chrono;
	uint8_t buf[RTC_YEAR_ADDR + 1] = {0};  // All at once, so that they belong to the same second
	if (I2C_Read(PCF85063_ADDRESS, RTC_CTRL_1_ADDR, buf, sizeof(buf)))
		return RTC_NO_ANSWER;

	// The highest bit of the seconds says that the clock has stood still
	if ((buf[RTC_CTRL_1_ADDR] & (RTC_CTRL_1_EXT_TEST | RTC_CTRL_1_STOP | RTC_CTRL_1_12_24))
			|| (buf[RTC_RAM_by_ADDR] != SET_BY_US && buf[RTC_RAM_by_ADDR] != SET_WITH_NO_ZONE)
			|| (buf[RTC_SECOND_ADDR] & 0x80))
		return RTC_NO_TIME;

	const uint8_t second = buf[RTC_SECOND_ADDR], minute = buf[RTC_MINUTE_ADDR] & 0x7F, hour = buf[RTC_HOUR_ADDR] & 0x3F;
	const uint8_t date = buf[RTC_DAY_ADDR] & 0x3F, mon = buf[RTC_MONTH_ADDR] & 0x1F, yr = buf[RTC_YEAR_ADDR];
	const year_month_day ymd(year(2000 + bcdToDec(yr)), month(bcdToDec(mon)), day(bcdToDec(date)));
	if (!isBcd(second) || !isBcd(minute) || !isBcd(hour) || !isBcd(date) || !isBcd(mon) || !isBcd(yr)
			|| second > 0x59 || minute > 0x59 || hour > 0x23 || !ymd.ok())
		return RTC_NO_TIME;

	const sys_seconds time = sys_days(ymd) + hours(bcdToDec(hour)) + minutes(bcdToDec(minute)) + seconds(bcdToDec(second));
	*utc = (time_t)time.time_since_epoch().count();
	if (no_zone)
		*no_zone = buf[RTC_RAM_by_ADDR] == SET_WITH_NO_ZONE;
	return RTC_OK;
}

bool PCF85063_Write_Time(time_t utc, bool no_zone)
{
	using namespace std::chrono;
	const sys_seconds time{seconds(utc)};
	const sys_days today = floor<days>(time);
	const year_month_day ymd(today);
	const hh_mm_ss<seconds> clock(time - today);
	const uint8_t buf[] = {no_zone ? SET_WITH_NO_ZONE : SET_BY_US,
						   decToBcd((int)clock.seconds().count()),
						   decToBcd((int)clock.minutes().count()),
						   decToBcd((int)clock.hours().count()),
						   decToBcd((int)(unsigned)ymd.day()),
						   decToBcd((int)weekday(today).c_encoding()),
						   decToBcd((int)(unsigned)ymd.month()),
						   decToBcd((int)ymd.year() - 2000)};

	// Stopping it makes the length of the first second known. If the power is cut before it runs again, it stays stopped,
	// and then PCF85063_Read_Time does not use it
	const uint8_t stopped = RTC_CTRL_1_CAP_SEL | RTC_CTRL_1_STOP;
	const uint8_t running = RTC_CTRL_1_CAP_SEL;
	return !I2C_Write(PCF85063_ADDRESS, RTC_CTRL_1_ADDR, &stopped, 1)
		&& !I2C_Write(PCF85063_ADDRESS, RTC_RAM_by_ADDR, buf, sizeof(buf))
		&& !I2C_Write(PCF85063_ADDRESS, RTC_CTRL_1_ADDR, &running, 1);
}

/******************************************************************************
function:	Reset PCF85063
parameter:
Info:		
******************************************************************************/
void PCF85063_Reset()
{
	uint8_t Value = RTC_CTRL_1_DEFAULT|RTC_CTRL_1_CAP_SEL|RTC_CTRL_1_SR;
	esp_err_t ret = I2C_Write(PCF85063_ADDRESS, RTC_CTRL_1_ADDR, &Value, 1);
	if(ret != ESP_OK)
		printf("PCF85063 : Reset failure\r\n");
}

/******************************************************************************
function:	Enable Alarm and Clear Alarm flag
parameter:			
Info:		
******************************************************************************/
void PCF85063_Enable_Alarm()
{
	uint8_t Value = RTC_CTRL_2_DEFAULT | RTC_CTRL_2_AIE;
	Value &= ~RTC_CTRL_2_AF;
	esp_err_t ret = I2C_Write(PCF85063_ADDRESS, RTC_CTRL_2_ADDR, &Value, 1);
	if(ret != ESP_OK)
		printf("PCF85063 : Failed to enable Alarm Flag and Clear Alarm Flag \r\n");
}

/******************************************************************************
function:	Get Alarm flag
parameter:			
Info:		
******************************************************************************/
uint8_t PCF85063_Get_Alarm_Flag()
{
	uint8_t Value = 0;
	esp_err_t ret = I2C_Read(PCF85063_ADDRESS, RTC_CTRL_2_ADDR, &Value, 1);
	if(ret != ESP_OK)
		printf("PCF85063 : Failed to obtain a warning flag.\r\n");
	else
		Value &= RTC_CTRL_2_AF | RTC_CTRL_2_AIE;
	//printf("Value = 0x%x",Value);
	return Value;
}

/******************************************************************************
function:	Set Alarm
parameter:			
Info:		
******************************************************************************/
void PCF85063_Set_Alarm(datetime_t time)
{

	uint8_t buf[5] ={
		(uint8_t)(decToBcd(time.second)&(~RTC_ALARM)),
		(uint8_t)(decToBcd(time.minute)&(~RTC_ALARM)),
		(uint8_t)(decToBcd(time.hour)&(~RTC_ALARM)),
		//decToBcd(time.day)&(~RTC_ALARM),
		//decToBcd(time.dotw)&(~RTC_ALARM)
		RTC_ALARM, 	//disalbe day
		RTC_ALARM	//disalbe weekday
	};
	esp_err_t ret = I2C_Write(PCF85063_ADDRESS, RTC_SECOND_ALARM, buf, sizeof(buf));
	if(ret != ESP_OK)
		printf("PCF85063 : Failed to set alarm flag\r\n");
}

/******************************************************************************
function:	Read Alarm
parameter:			
Info:		
******************************************************************************/
void PCF85063_Read_Alarm(datetime_t *time)
{
	uint8_t buf[5] = {0};
	esp_err_t ret = I2C_Read(PCF85063_ADDRESS, RTC_SECOND_ALARM, buf, sizeof(buf));
	if(ret != ESP_OK)
		printf("PCF85063 : Failed to read the alarm sign\r\n");
	else{
		time->second = bcdToDec(buf[0] & 0x7F);
		time->minute = bcdToDec(buf[1] & 0x7F);
		time->hour = bcdToDec(buf[2] & 0x3F);
		time->day = bcdToDec(buf[3] & 0x3F);
		time->dotw = bcdToDec(buf[4] & 0x07);
	}
}


/******************************************************************************
function:	Convert normal decimal numbers to binary coded decimal
parameter:			
Info:		
******************************************************************************/
static uint8_t decToBcd(int val)
{
	return (uint8_t)((val / 10 * 16) + (val % 10));
}

/******************************************************************************
function:	Convert binary coded decimal to normal decimal numbers
parameter:			
Info:		
******************************************************************************/
static int bcdToDec(uint8_t val)
{
	return (int)((val / 16 * 10) + (val % 16));
}

/******************************************************************************
function:	
parameter:	
Info:		
******************************************************************************/
void datetime_to_str(char *datetime_str,datetime_t time)
{
	sprintf(datetime_str, " %d.%d.%d  %d %d:%d:%d ", time.year, time.month, 
			time.day, time.dotw, time.hour, time.minute, time.second);
} 
