#include "MotionControl.h"

#include "FaceControl.h"
#include "KEY.h"
#include "lcd.h"
#include "PositionLoop.h"
#include "Usart_Data.h"
#include "usart.h"

#include <stdio.h>

#define MOTION_CONTROL_FACE_DEAD_ZONE             15
#define MOTION_CONTROL_FACE_X_STEP_DIVISOR        2
#define MOTION_CONTROL_FACE_Y_STEP_DIVISOR        3
#define MOTION_CONTROL_FACE_MIN_STEP_0P1DEG       8
static PositionLoop_HandleTypeDef motion_pos_loop;
static uint8_t motion_motor_started[2] = {0U, 0U};
static int32_t motion_actual_speed_rpm[2] = {0, 0};
static int32_t motion_actual_position_0p1deg[2] = {0, 0};
static int32_t motion_init_position_0p1deg[2] = {
    MOTION_CONTROL_MOTOR1_POWERON_POS_0P1DEG,
    MOTION_CONTROL_MOTOR2_POWERON_POS_0P1DEG
};
static uint8_t motion_feedback_frame[12];
static uint8_t motion_feedback_len = 0;
static uint8_t motion_feedback_receiving = 0;

/**
  * @brief  将电机 ID 转换为位置环电机枚举。
  * @param  motor_id 电机 ID，目前支持 1 和 2。
  * @retval 位置环电机枚举，非法 ID 默认返回电机 1。
  */
static PositionLoop_Motor MotionControl_ToPositionMotor(uint8_t motor_id)
{
    return (motor_id == 2U) ? POSITION_LOOP_MOTOR_2 : POSITION_LOOP_MOTOR_1;
}

/**
  * @brief  获取电机启动状态数组下标。
  * @param  motor_id 电机 ID，目前支持 1 和 2。
  * @retval 数组下标，非法 ID 默认返回 0。
  */
static uint8_t MotionControl_ToMotorIndex(uint8_t motor_id)
{
    return (motor_id == 2U) ? 1U : 0U;
}

static int32_t MotionControl_FaceStepFromError(int16_t error, int16_t divisor)
{
    int32_t step;

    if ((error >= -MOTION_CONTROL_FACE_DEAD_ZONE) &&
        (error <= MOTION_CONTROL_FACE_DEAD_ZONE)) {
        return 0;
    }

    step = (int32_t)error / divisor;
    if (step == 0) {
        step = (error > 0) ? MOTION_CONTROL_FACE_MIN_STEP_0P1DEG :
                             -MOTION_CONTROL_FACE_MIN_STEP_0P1DEG;
    }

    return step;
}

/**
  * @brief  计算 F32C 电机反馈帧异或校验值。
  * @param  data 参与校验的数据缓冲区。
  * @param  len 参与校验的字节数。
  * @retval 异或校验值。
  */
static uint8_t MotionControl_Bcc(const uint8_t *data, uint8_t len)
{
    uint8_t sum = 0;

    for (uint8_t i = 0; i < len; i++) {
        sum ^= data[i];
    }

    return sum;
}

/**
  * @brief  解析一帧电机反馈数据并更新实际值缓存。
  * @note   类型 0x00 表示速度，类型 0x01 表示位置。
  * @param  frame 电机反馈帧。
  * @param  len 反馈帧长度。
  * @retval 无。
  */
static void MotionControl_ParseFeedbackFrame(const uint8_t *frame, uint8_t len)
{
    uint8_t motor_id;
    uint8_t data_type;
    uint8_t motor_index;
    int32_t value;

    if ((frame == NULL) || (len < 9U)) {
        return;
    }

    if ((frame[0] != 0x7AU) || (frame[8] != 0x7BU)) {
        return;
    }

    if (frame[7] != MotionControl_Bcc(frame, 7U)) {
        return;
    }

    motor_id = frame[1];
    data_type = frame[2];
    if ((motor_id != 1U) && (motor_id != 2U)) {
        return;
    }

    motor_index = MotionControl_ToMotorIndex(motor_id);
    value = (int32_t)(((uint32_t)frame[3] << 24) |
                      ((uint32_t)frame[4] << 16) |
                      ((uint32_t)frame[5] << 8) |
                      ((uint32_t)frame[6]));

    if (data_type == 0x00U) {
        motion_actual_speed_rpm[motor_index] = value;
    } else if (data_type == 0x01U) {
        motion_actual_position_0p1deg[motor_index] = value;
    }
}

/**
  * @brief  请求电机反馈实际速度和实际位置。
  * @note   周期调用，避免 LCD 上的实际值长期不更新。
  * @retval 无。
  */
static void MotionControl_RequestFeedbackTask(void)
{
    static uint32_t last_request_tick = 0U;
    static uint8_t request_position = 0U;
    uint32_t now = HAL_GetTick();

    if ((now - last_request_tick) < 200U) {
        return;
    }
    last_request_tick = now;

    if (request_position == 0U) {
        (void)PositionLoop_RequestSpeedFeedback(&motion_pos_loop);
        request_position = 1U;
    } else {
        (void)PositionLoop_RequestFeedback(&motion_pos_loop);
        request_position = 0U;
    }
}

/**
  * @brief  将 0.1 度单位的位置格式化为一位小数字符串。
  * @param  value_0p1deg 位置值，单位 0.1 度。
  * @param  out 输出字符串缓冲区。
  * @param  out_size 输出字符串缓冲区长度。
  * @retval 无。
  */
static void MotionControl_FormatPosition(int32_t value_0p1deg, char *out, uint16_t out_size)
{
    int32_t abs_value = value_0p1deg;
    const char *sign = "";

    if (value_0p1deg < 0) {
        sign = "-";
        abs_value = -value_0p1deg;
    }

    (void)snprintf(out, out_size, "%s%ld.%ld", sign, (long)(abs_value / 10), (long)(abs_value % 10));
}

/**
  * @brief  在 LCD 上显示电机实际速度和实际位置。
  * @retval 无。
  */
static void MotionControl_DisplayActualValues(void)
{
    char line[24];
    char pos_text[16];

    MotionControl_FormatPosition(motion_actual_position_0p1deg[0], pos_text, sizeof(pos_text));
    (void)snprintf(line, sizeof(line), "M1 V:%ld", (long)motion_actual_speed_rpm[0]);
    LCD_ShowString(0, 0, (const u8 *)"                ", WHITE, BLACK, 16, 0);
    LCD_ShowString(0, 0, (const u8 *)line, WHITE, BLACK, 16, 0);
    (void)snprintf(line, sizeof(line), "M1 P:%s", pos_text);
    LCD_ShowString(0, 16, (const u8 *)"                ", WHITE, BLACK, 16, 0);
    LCD_ShowString(0, 16, (const u8 *)line, WHITE, BLACK, 16, 0);

    MotionControl_FormatPosition(motion_actual_position_0p1deg[1], pos_text, sizeof(pos_text));
    (void)snprintf(line, sizeof(line), "M2 V:%ld", (long)motion_actual_speed_rpm[1]);
    LCD_ShowString(0, 32, (const u8 *)"                ", WHITE, BLACK, 16, 0);
    LCD_ShowString(0, 32, (const u8 *)line, WHITE, BLACK, 16, 0);
    (void)snprintf(line, sizeof(line), "M2 P:%s", pos_text);
    LCD_ShowString(0, 48, (const u8 *)"                ", WHITE, BLACK, 16, 0);
    LCD_ShowString(0, 48, (const u8 *)line, WHITE, BLACK, 16, 0);
}

/**
  * @brief  上电后让两个电机自动到达固定位置。
  * @note   位置单位为 0.1 度，例如 900 表示 90.0 度。
  * @retval 无。
  */
static void MotionControl_GotoPowerOnPosition(void)
{
    PositionLoop_SetSpeed(&motion_pos_loop,
                          MOTION_CONTROL_POWERON_SPEED_RPM,
                          MOTION_CONTROL_POWERON_SPEED_RPM);
    PositionLoop_SetTarget(&motion_pos_loop,
                           motion_init_position_0p1deg[0],
                           motion_init_position_0p1deg[1]);

    if (PositionLoop_Start(&motion_pos_loop) == HAL_OK) {
        motion_motor_started[0] = 1U;
        motion_motor_started[1] = 1U;
    }
}

/**
  * @brief  执行一条串口位置环控制命令。
  * @note   命令格式：@1-50-900@，表示 1 号电机速度 50RPM，目标位置 90.0 度。
  * @param  cmd 已解析的串口命令。
  * @retval 无。
  */
static void MotionControl_ApplyCommand(const Usart_MotorCommand *cmd)
{
    PositionLoop_Motor motor;
    uint8_t motor_index;

    if ((cmd == NULL) || ((cmd->motor_id != 1U) && (cmd->motor_id != 2U))) {
        return;
    }

    motor = MotionControl_ToPositionMotor(cmd->motor_id);
    motor_index = MotionControl_ToMotorIndex(cmd->motor_id);

    PositionLoop_SetMotorSpeed(&motion_pos_loop, motor, cmd->speed_rpm);
    PositionLoop_SetMotorTarget(&motion_pos_loop, motor, cmd->position_0p1deg);

    if (motion_motor_started[motor_index] == 0U) {
        if (PositionLoop_StartMotor(&motion_pos_loop, motor) == HAL_OK) {
            motion_motor_started[motor_index] = 1U;
        }
    } else {
        (void)PositionLoop_UpdateMotor(&motion_pos_loop, motor);
    }
}

/**
  * @brief  获取按键事件名称，方便 USART1 调试输出。
  * @param  key 按键事件。
  * @retval 按键事件字符串。
  */
static const char *MotionControl_KeyName(Key_Value key)
{
    switch (key) {
    case KEY1_SHORT: return "KEY1 SHORT";
    case KEY1_LONG:  return "KEY1 LONG";
    case KEY2_SHORT: return "KEY2 SHORT";
    case KEY2_LONG:  return "KEY2 LONG";
    case KEY3_SHORT: return "KEY3 SHORT";
    case KEY3_LONG:  return "KEY3 LONG";
    case KEY4_SHORT: return "KEY4 SHORT";
    case KEY4_LONG:  return "KEY4 LONG";
    default:         return "KEY NONE";
    }
}

/**
  * @brief  通过 USART1 打印按键事件和执行结果。
  * @param  key 按键事件。
  * @param  action 按键对应动作。
  * @param  status 动作执行状态。
  * @retval 无。
  */
static void MotionControl_PrintKeyEvent(Key_Value key, const char *action, HAL_StatusTypeDef status)
{
    my_printf(&huart1,
              "[KEY] %s, action:%s, status:%s\r\n",
              MotionControl_KeyName(key),
              action,
              (status == HAL_OK) ? "OK" : "ERR");
}

/**
  * @brief  通过 USART1 打印当前记录的初始化位置。
  * @retval 无。
  */
static void MotionControl_PrintInitPosition(void)
{
    my_printf(&huart1,
              "[INIT] M1:%ld, M2:%ld\r\n",
              (long)motion_init_position_0p1deg[0],
              (long)motion_init_position_0p1deg[1]);
}

/**
  * @brief  处理 KEY1~KEY4 的运动控制功能。
  * @note   KEY1 失能，KEY2 使能，KEY3 回初始化位置，KEY4 按当前反馈位置立即停止。
  * @retval 无。
  */
static void MotionControl_HandleKeyTask(void)
{
    Key_Value key = Key_GetValue();
    HAL_StatusTypeDef status;

    switch (key) {
    case KEY1_SHORT:
    case KEY1_LONG:
        FaceControl_SetTrackingEnabled(0U);
        status = MotionControl_DisableAll();
        MotionControl_PrintKeyEvent(key, "disable face track", status);
        break;

    case KEY2_SHORT:
    case KEY2_LONG:
        status = MotionControl_EnableAll();
        if (status == HAL_OK) {
            MotionControl_GotoInitPosition();
        }
        MotionControl_PrintKeyEvent(key, "goto init position", status);
        break;

    case KEY3_SHORT:
    case KEY3_LONG:
        FaceControl_SetTrackingEnabled(1U);
        MotionControl_PrintKeyEvent(key, "enable face track", HAL_OK);
        break;

    case KEY4_SHORT:
        status = MotionControl_StopNow();
        MotionControl_PrintKeyEvent(key, "stop now", status);
        break;

    case KEY4_LONG:
        MotionControl_RecordInitPosition();
        MotionControl_PrintKeyEvent(key, "record init position", HAL_OK);
        MotionControl_PrintInitPosition();
        break;

    default:
        break;
    }
}

/**
  * @brief  初始化运动控制模块。
  * @note   默认使用 1 号和 2 号电机，并进入多圈位置模式。
  * @retval 无。
  */
void MotionControl_Init(void)
{
    motion_motor_started[0] = 0U;
    motion_motor_started[1] = 0U;

    PositionLoop_Init(&motion_pos_loop, 1U, 2U, POSITION_LOOP_MODE_MULTI_T);
    MotionControl_GotoPowerOnPosition();
}

/**
  * @brief  运动控制周期任务。
  * @note   在主循环中持续调用，用于解析 USART1 命令并控制对应电机。
  * @retval 无。
  */
void MotionControl_Task(void)
{
    Usart_MotorCommand cmd;

    MotionControl_HandleKeyTask();

    if (Usart_Data_TryParseMotorCommand(&cmd) != 0U) {
        MotionControl_ApplyCommand(&cmd);
    }

    MotionControl_RequestFeedbackTask();
}

/**
  * @brief  LCD 显示刷新任务。
  * @note   在主循环调用，内部按 300ms 周期刷新，显示电机实际速度和实际位置。
  * @retval 无。
  */
void MotionControl_DisplayTask(void)
{
    static uint32_t last_display_tick = 0U;
    uint32_t now = HAL_GetTick();

    if ((now - last_display_tick) < 300U) {
        return;
    }
    last_display_tick = now;

    MotionControl_DisplayActualValues();
}

/**
  * @brief  将 USART3 接收到的单字节推入电机反馈帧解析器。
  * @param  byte USART3 接收到的 1 字节数据。
  * @retval 无。
  */
void MotionControl_PushFeedbackByte(uint8_t byte)
{
    if (byte == 0x7AU) {
        motion_feedback_receiving = 1U;
        motion_feedback_len = 0U;
    }

    if (motion_feedback_receiving == 0U) {
        return;
    }

    if (motion_feedback_len < sizeof(motion_feedback_frame)) {
        motion_feedback_frame[motion_feedback_len++] = byte;
    } else {
        motion_feedback_receiving = 0U;
        motion_feedback_len = 0U;
        return;
    }

    if (byte == 0x7BU) {
        MotionControl_ParseFeedbackFrame(motion_feedback_frame, motion_feedback_len);
        motion_feedback_receiving = 0U;
        motion_feedback_len = 0U;
    }
}

/**
  * @brief  失能两个电机。
  * @retval HAL 状态。
  */
HAL_StatusTypeDef MotionControl_DisableAll(void)
{
    HAL_StatusTypeDef status;

    status = PositionLoop_Disable(&motion_pos_loop);
    if (status == HAL_OK) {
        motion_motor_started[0] = 0U;
        motion_motor_started[1] = 0U;
    }

    return status;
}

/**
  * @brief  使能两个电机并重新进入当前位置环控制。
  * @retval HAL 状态。
  */
HAL_StatusTypeDef MotionControl_EnableAll(void)
{
    HAL_StatusTypeDef status;

    status = PositionLoop_StartFast(&motion_pos_loop);
    if (status == HAL_OK) {
        motion_motor_started[0] = 1U;
        motion_motor_started[1] = 1U;
    }

    return status;
}

/**
  * @brief  让两个电机回到上电初始化位置。
  * @note   初始化位置由 MOTION_CONTROL_MOTORx_POWERON_POS_0P1DEG 宏设置。
  * @retval 无。
  */
void MotionControl_GotoInitPosition(void)
{
    PositionLoop_SetSpeed(&motion_pos_loop,
                          MOTION_CONTROL_POWERON_SPEED_RPM,
                          MOTION_CONTROL_POWERON_SPEED_RPM);
    PositionLoop_SetTarget(&motion_pos_loop,
                           motion_init_position_0p1deg[0],
                           motion_init_position_0p1deg[1]);

    if (PositionLoop_UpdateSpeed(&motion_pos_loop) != HAL_OK) {
        return;
    }

    if (PositionLoop_Update(&motion_pos_loop) == HAL_OK) {
        motion_motor_started[0] = 1U;
        motion_motor_started[1] = 1U;
    }
}

/**
  * @brief  将最近一次反馈的实际位置记录为新的初始化位置。
  * @note   当前实现保存到 RAM，断电后恢复为 MotionControl.h 中的默认宏。
  * @retval 无。
  */
void MotionControl_RecordInitPosition(void)
{
    motion_init_position_0p1deg[0] = motion_actual_position_0p1deg[0];
    motion_init_position_0p1deg[1] = motion_actual_position_0p1deg[1];
}

/**
  * @brief  立即停止当前动作。
  * @note   将目标位置改为最近一次反馈的实际位置，并把运行速度设为 0。
  * @retval HAL 状态。
  */
HAL_StatusTypeDef MotionControl_StopNow(void)
{
    HAL_StatusTypeDef status;

    PositionLoop_SetSpeed(&motion_pos_loop, 0, 0);
    PositionLoop_SetTarget(&motion_pos_loop,
                           motion_actual_position_0p1deg[0],
                           motion_actual_position_0p1deg[1]);

    status = PositionLoop_UpdateSpeed(&motion_pos_loop);
    if (status != HAL_OK) {
        return status;
    }

    status = PositionLoop_Update(&motion_pos_loop);
    if (status == HAL_OK) {
        motion_motor_started[0] = 1U;
        motion_motor_started[1] = 1U;
    }

    return status;
}

/**
  * @brief  失能指定电机。
  * @param  motor_id 电机 ID，目前支持 1 和 2。
  * @retval HAL 状态。
  */
HAL_StatusTypeDef MotionControl_DisableMotor(uint8_t motor_id)
{
    HAL_StatusTypeDef status;
    PositionLoop_Motor motor;
    uint8_t motor_index;

    if ((motor_id != 1U) && (motor_id != 2U)) {
        return HAL_ERROR;
    }

    motor = MotionControl_ToPositionMotor(motor_id);
    motor_index = MotionControl_ToMotorIndex(motor_id);

    status = PositionLoop_DisableMotor(&motion_pos_loop, motor);
    if (status == HAL_OK) {
        motion_motor_started[motor_index] = 0U;
    }

    return status;
}

HAL_StatusTypeDef MotionControl_TrackFaceOffset(int16_t face_x, int16_t face_y)
{
    int32_t motor1_step;
    int32_t motor2_step;
    int32_t motor2_target;
    HAL_StatusTypeDef status;

    motor1_step = MotionControl_FaceStepFromError(face_x, MOTION_CONTROL_FACE_X_STEP_DIVISOR);
    motor2_step = MotionControl_FaceStepFromError(face_y, MOTION_CONTROL_FACE_Y_STEP_DIVISOR);

    if ((motor1_step == 0) && (motor2_step == 0)) {
        return HAL_OK;
    }

    motor2_target = motion_pos_loop.motor2_target_position + motor2_step;

    if ((motion_motor_started[0] == 0U) || (motion_motor_started[1] == 0U)) {
        PositionLoop_SetSpeed(&motion_pos_loop,
                              MOTION_CONTROL_FACE_TRACK_SPEED_RPM,
                              MOTION_CONTROL_FACE_TRACK_SPEED_RPM);
        PositionLoop_SetTarget(&motion_pos_loop,
                               motion_pos_loop.motor1_target_position + motor1_step,
                               motor2_target);
        status = PositionLoop_StartFast(&motion_pos_loop);
    } else {
        if (motor1_step != 0) {
            PositionLoop_SetMotorSpeed(&motion_pos_loop,
                                       POSITION_LOOP_MOTOR_1,
                                       MOTION_CONTROL_FACE_YAW_SPEED_RPM);
            PositionLoop_SetMotorTarget(&motion_pos_loop,
                                        POSITION_LOOP_MOTOR_1,
                                        motion_pos_loop.motor1_target_position + motor1_step);
            status = PositionLoop_UpdateMotorSpeed(&motion_pos_loop, POSITION_LOOP_MOTOR_1);
            if (status != HAL_OK) {
                return status;
            }
            HAL_Delay(5);
            status = PositionLoop_UpdateMotor(&motion_pos_loop, POSITION_LOOP_MOTOR_1);
            if (status != HAL_OK) {
                return status;
            }
            HAL_Delay(5);
        }

        if (motor2_step != 0) {
            PositionLoop_SetMotorSpeed(&motion_pos_loop,
                                       POSITION_LOOP_MOTOR_2,
                                       MOTION_CONTROL_FACE_TRACK_SPEED_RPM);
            PositionLoop_SetMotorTarget(&motion_pos_loop,
                                        POSITION_LOOP_MOTOR_2,
                                        motor2_target);
            status = PositionLoop_UpdateMotorSpeed(&motion_pos_loop, POSITION_LOOP_MOTOR_2);
            if (status != HAL_OK) {
                return status;
            }
            HAL_Delay(5);
            status = PositionLoop_UpdateMotor(&motion_pos_loop, POSITION_LOOP_MOTOR_2);
        }
    }

    if (status == HAL_OK) {
        motion_motor_started[0] = 1U;
        motion_motor_started[1] = 1U;
    }

    return status;
}
