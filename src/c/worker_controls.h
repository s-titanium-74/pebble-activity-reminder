#pragma once

#include <stdbool.h>
#include <stdint.h>

int32_t worker_active_interval(void);
int32_t worker_monitoring_paused(void);
int32_t worker_is_running(void);
int32_t worker_settings_value(int32_t field);
int32_t worker_save_settings(int32_t interval, int32_t window, int32_t steps, int32_t vibration);
int32_t worker_schedule_value(int32_t field);
int32_t worker_save_schedule(int32_t enabled, int32_t start, int32_t end);
int32_t worker_ensure_schedule(void);
int32_t worker_release_idle(void);
int32_t worker_start(void);
int32_t worker_stop(void);
int32_t worker_acknowledge_activity(void);
int32_t worker_acknowledgment_received(void);
bool worker_pending_notice(void);
int32_t worker_take_notice(void);
int32_t worker_summary_value(int32_t field);
bool worker_pending_reminder(void);
uint32_t worker_take_reminder(void);
uint32_t worker_elapsed_activity_minutes(uint32_t timestamp);
bool worker_controls_subscribe(void);
