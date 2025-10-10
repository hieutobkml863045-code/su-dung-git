/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include <stdlib.h>
/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "lcd_i2c.h"
#include <stdio.h>
/* Prototype để dùng hàm keypad nếu bạn đặt thân hàm ở dưới */
//void KeyPad_Init(void);
//char KeyPad_ReadKey(void);
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
// Row pins (outputs)
#define ROW_1_PIN GPIO_PIN_0
#define ROW_2_PIN GPIO_PIN_1
#define ROW_3_PIN GPIO_PIN_2
#define ROW_4_PIN GPIO_PIN_3
#define ROW_PORT  GPIOA

// Column pins (inputs)
#define COL_1_PIN GPIO_PIN_4
#define COL_2_PIN GPIO_PIN_5
#define COL_3_PIN GPIO_PIN_6
#define COL_4_PIN GPIO_PIN_7
#define COL_PORT  GPIOA
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;

/* USER CODE BEGIN PV */
LCD_I2C_HandleTypeDef hlcd;   // Handle cho LCD
LCD_I2C_HandleTypeDef hlcd;

/* Bản đồ phím 4x4 */
const char keyMap[4][4] = {
    {'1','2','3','C'},
    {'4','5','6','U'},
    {'7','8','9','D'},
    {'D','0','L','R'}
};

/* Mảng pin để tiện quét */
uint16_t rowPins[4] = {ROW_1_PIN, ROW_2_PIN, ROW_3_PIN, ROW_4_PIN};
uint16_t colPins[4] = {COL_1_PIN, COL_2_PIN, COL_3_PIN, COL_4_PIN};
/* Dữ liệu hiển thị */
typedef struct { uint8_t hh, mm; } feed_time_t;
feed_time_t feed[3] = { {7,30}, {12,0}, {18,0} }; // mặc định
uint32_t weight_g = 250; // ví dụ 250 g

/* Trạng thái chỉnh sửa */
typedef enum { FIELD_T1=0, FIELD_T2=1, FIELD_T3=2, FIELD_W=3 } field_t;
uint8_t edit_mode = 0;     // 0: xem, 1: chỉnh
field_t cur_field = FIELD_T1;
uint8_t cur_digit = 0;     // vị trí digit trong field (0..3 với hh:mm, 0..5 với weight)
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
//them
static inline uint8_t _isdigit(char k){
  return (k>='0' && k<='9');
}
static char key_to_digit(char k){
  if (k=='I') return '0';      // map 'I' -> '0'
  if (k>='1' && k<='8') return k;
  return 0;
}

/* In toàn bộ 4 dòng (20 ký tự) */
static void lcd_print_all(void){
  char line[21];

  snprintf(line, sizeof(line), "T1: %02u:%02u            ", feed[0].hh, feed[0].mm);
  line[20]='\011'; lcd_set_cursor(&hlcd,0,0); lcd_send_string(&hlcd,line);

  snprintf(line, sizeof(line), "T2: %02u:%02u            ", feed[1].hh, feed[1].mm);
  line[20]='\0'; lcd_set_cursor(&hlcd,0,1); lcd_send_string(&hlcd,line);

  snprintf(line, sizeof(line), "T3: %02u:%02u            ", feed[2].hh, feed[2].mm);
  line[20]='\0'; lcd_set_cursor(&hlcd,0,2); lcd_send_string(&hlcd,line);

  snprintf(line, sizeof(line), "W: %5lu g           ", (unsigned long)weight_g);
  line[20]='\0'; lcd_set_cursor(&hlcd,0,3); lcd_send_string(&hlcd,line);
}

/* Đưa con trỏ LCD vào đúng vị trí đang chỉnh */
static void lcd_place_cursor(void){
  if (!edit_mode) return;
  uint8_t col=0, row=0;
  switch(cur_field){
    case FIELD_T1: row=0; break;
    case FIELD_T2: row=1; break;
    case FIELD_T3: row=2; break;
    case FIELD_W : row=3; break;
  }
  if (cur_field != FIELD_W){
    // layout: "Tn: hh:mm"
    // digit indices: 0(hh_tens) 1(hh_ones) 2(mm_tens) 3(mm_ones)
    static const uint8_t pos[4] = {4,5,7,8};
    if (cur_digit>3) cur_digit=3;
    col = pos[cur_digit];
  } else {
    // "W: %5lu g" -> số bắt đầu tại col=3, độ dài 5
    if (cur_digit>5) cur_digit=5;
    col = 3 + cur_digit; // 0..5 (cho phép 6 chữ số)
  }
  lcd_set_cursor(&hlcd, col, row);
}

/* Áp digit mới vào field đang chỉnh (validate range) */
static void apply_digit_to_field(char d){
  /* d là '0'..'9' */
  if (cur_field != FIELD_W){
    feed_time_t *t = &feed[cur_field];
    uint8_t tmp_h = t->hh, tmp_m = t->mm;
    switch(cur_digit){
      case 0: tmp_h = ( (d-'0')*10 + (tmp_h%10) ); break;
      case 1: tmp_h = ( (tmp_h/10)*10 + (d-'0') ); break;
      case 2: tmp_m = ( (d-'0')*10 + (tmp_m%10) ); break;
      case 3: tmp_m = ( (tmp_m/10)*10 + (d-'0') ); break;
    }
    // clamp hợp lệ
    if (tmp_h>23) tmp_h = 23;
    if (tmp_m>59) tmp_m = 59;
    t->hh = tmp_h; t->mm = tmp_m;
    // tiến sang digit kế
    if (cur_digit<3) cur_digit++;
  } else {
    // weight: viết đè từng digit, nếu vượt 6 digit thì kẹp 6
    char buf[16];
    snprintf(buf,sizeof(buf),"%lu",(unsigned long)weight_g);
    size_t len = strlen(buf);
    // đảm bảo độ dài 6: pad trái bằng '0' cho dễ chỉnh
    char six[7]; memset(six,'0',6); six[6]='\0';
    if (len>=6) memcpy(six, &buf[len-6], 6);
    else memcpy(&six[6-len], buf, len);

    if (cur_digit>5) cur_digit=5;
    six[cur_digit] = d;
    // bỏ leading zeros khi convert
    weight_g = (uint32_t)strtoul(six, NULL, 10);
    if (cur_digit<5) cur_digit++;
  }
}

/* Keypad: init + read (scan) */
void KeyPad_Init(void){
  __HAL_RCC_GPIOA_CLK_ENABLE();
  GPIO_InitTypeDef GPIO_InitStruct={0};
  // Rows output
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.Pin = ROW_1_PIN|ROW_2_PIN|ROW_3_PIN|ROW_4_PIN;
  HAL_GPIO_Init(ROW_PORT, &GPIO_InitStruct);
  HAL_GPIO_WritePin(ROW_PORT, ROW_1_PIN|ROW_2_PIN|ROW_3_PIN|ROW_4_PIN, GPIO_PIN_SET);
  // Cols input PU
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Pin = COL_1_PIN|COL_2_PIN|COL_3_PIN|COL_4_PIN;
  HAL_GPIO_Init(COL_PORT, &GPIO_InitStruct);
}

char KeyPad_ReadKey(void){
  char key=0;
  for(int r=0;r<4;r++){
    HAL_GPIO_WritePin(ROW_PORT, rowPins[r], GPIO_PIN_RESET);
    HAL_Delay(1);
    for(int c=0;c<4;c++){
      if (HAL_GPIO_ReadPin(COL_PORT, colPins[c])==GPIO_PIN_RESET){
        HAL_Delay(18);
        if (HAL_GPIO_ReadPin(COL_PORT, colPins[c])==GPIO_PIN_RESET){
          key = keyMap[r][c];
          while(HAL_GPIO_ReadPin(COL_PORT, colPins[c])==GPIO_PIN_RESET){}
          HAL_Delay(18);
        }
      }
    }
    HAL_GPIO_WritePin(ROW_PORT, rowPins[r], GPIO_PIN_SET);
  }
  return key;
}
//endthem
static void lcd_show_key_once(char k)
{
  char line1[17];
  snprintf(line1, sizeof(line1), "Key: %c           ", (k ? k : '-')); // pad đủ 16 ký tự
  lcd_set_cursor(&hlcd, 0, 0);
  lcd_send_string(&hlcd, line1);
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_I2C1_Init();
  /* USER CODE BEGIN 2 */
  KeyPad_Init();

  lcd_i2c_init(&hlcd, &hi2c1, 20, 4, (0x27 << 1));  // LCD 20x4
  lcd_clear(&hlcd);
  lcd_print_all();
  lcd_send_cmd(&hlcd, lcd_displaycontrol | lcd_display_on | lcd_cursor_off | lcd_blinkOff);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    char k = KeyPad_ReadKey();
    if (k){
      // Vào chế độ chỉnh
      if (k=='C'){
        edit_mode = 1;
        // bật cursor nhấp nháy để thấy con trỏ
        lcd_send_cmd(&hlcd, lcd_displaycontrol | lcd_display_on | lcd_cursor_on | lcd_blinkOn);
        lcd_print_all();
        lcd_place_cursor();
      }
      // Hoàn thành/thoát chỉnh
      else if (k=='D'){
        edit_mode = 0;
        lcd_print_all();
        lcd_send_cmd(&hlcd, lcd_displaycontrol | lcd_display_on | lcd_cursor_off | lcd_blinkOff);
      }
      else if (edit_mode){
        // Di chuyển con trỏ
        if (k=='U'){
          if (cur_field==FIELD_T1) cur_field=FIELD_W;
          else cur_field = (field_t)(cur_field-1);
          // reset vị trí digit hợp lý
          cur_digit = (cur_field==FIELD_W)?0:0;
          lcd_print_all(); lcd_place_cursor();
        } else if (k=='D'){
          if (cur_field==FIELD_W) cur_field=FIELD_T1;
          else cur_field = (field_t)(cur_field+1);
          cur_digit = (cur_field==FIELD_W)?0:0;
          lcd_print_all(); lcd_place_cursor();
        } else if (k=='L'){
          if (cur_field!=FIELD_W){
            if (cur_digit==0) cur_digit=3; else cur_digit--;
          } else {
            if (cur_digit==0) cur_digit=5; else cur_digit--;
          }
          lcd_place_cursor();
        } else if (k=='R'){
          if (cur_field!=FIELD_W){
            cur_digit = (cur_digit+1) % 4;
          } else {
            cur_digit = (cur_digit+1) % 6;
          }
          lcd_place_cursor();
        } else {
          // Số: ghi đè digit tại vị trí hiện tại
          char d = key_to_digit(k);
          if (d){
            apply_digit_to_field(d);
            lcd_print_all();
            lcd_place_cursor();
          }
        }
      }
      HAL_Delay(30);
    }
  }
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
