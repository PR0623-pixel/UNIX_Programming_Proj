#ifndef LOG_ANALYZER_H
#define LOG_ANALYZER_H

#include "common.h"

/*
 * filepath 파일을 mmap으로 읽어 keyword가 포함된 줄을 검색 및 출력한다.
 * save_to_report가 0이 아니면 매칭된 줄을 REPORT_DIR/alert.log (0640 권한)에 저장한다.
 * 반환값: 매칭된 줄 수 (실패 시 -1)
 */
int analyze_log_mmap(const char *filepath, const char *keyword, int save_to_report);

/*
 * REPORT_DIR/alert.log 파일에 0640 권한으로 중요 알람/검색 결과를 추가 기록한다.
 * 반환값: 성공 시 0, 실패 시 -1
 */
int append_alert_report(const char *source_tag, const char *line_text);

#endif
