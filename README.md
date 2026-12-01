# 3-2 UNIX Programming Project 현황
# LogWatch-IPC (다중 채널 실시간 로그 수집기 및 이상 탐지 엔진)

유닉스 시스템 프로그래밍의 핵심 개념(프로세스, 스레드, 파일 I/O, 디렉터리/권한, 메모리 매핑, System V IPC 및 익명 파이프)을 통합한 **크로스 플랫폼(Ubuntu 22.04 / macOS) 실시간 로그 감시 및 이상 탐지 시스템**입니다.

---

## 1. 구현 단계 및 아키텍처 (Implementation Phases)

전체 프로젝트는 충돌 없이 병렬 개발할 수 있도록 **공통 코어**, **구역 A(백엔드 데몬)**, **구역 B(관리자 CLI & `mmap` 분석기)**로 모듈화되어 있습니다.

### 전체 데이터 및 IPC 흐름
```text
[더미 로그 파일들: web.log, auth.log, db.log]
       │  (lseek / fstat / read 증분 수집)
       ▼
[수집 워커 자식 프로세스들] ──(fork() 동적 생성)
       │  (익명 파이프 pipe() 스트리밍)
       ▼
[마스터 데몬: logwatchd] ◄──(System V 공유 메모리 + 세마포어)──► [관리자 CLI: logwatch_cli]
       │  (pthread 멀티스레드 분석 및 시스템 부하 감시)              │
       └──────────(System V 메시지 큐: 알람/제어 패킷)─────────────┘
```

### 단계별 구현 현황
* **Phase 1: 크로스 플랫폼 기반 및 환경 구축 (완료)**
  * `include/common.h`: Linux(`union semun` 명시 선언) 및 macOS(`sys/sem.h` 내장) 분기 처리, VirtualBox 공유 폴더 이슈 방지를 위한 `/tmp/logwatch` 작업 경로 통일.
  * `scripts/setup.sh`: 디렉터리(`0750`), 로그 파일(`0640`), `ftok()`용 키 기준 파일(`ipc.key`) 자동 생성.
* **Phase 2: System V IPC 및 시스템 모니터링 모듈 (완료)**
  * `src/ipc_sysv.c`: `ftok()` 기반 메시지 큐, 공유 메모리, 세마포어(`SEM_UNDO` 적용) 생성/연결 및 종료 시 `IPC_RMID` 일괄 해제.
  * `src/sys_monitor.c`: `uname()`, `getloadavg()`, 프로세스 RSS 메모리 조회(Ubuntu `/proc/[pid]/status` 및 macOS `mach task_info` 호환).
* **Phase 3: 구역 A — 백엔드 수집기 및 마스터 데몬 (완료)**
  * `src/log_collector.c`: `opendir`/`readdir`로 `.log` 파일 탐색, `fstat()`으로 파일 크기 및 `inode` 변경(로그 로테이션) 감지 후 `lseek()` 기반 증분 읽기.
  * `src/main_daemon.c`: 백그라운드 데몬화(`-d` 옵션, `setsid`/`dup2`), 워커 `fork()`, 수신/분석/명령 처리용 `pthread` 병렬 운영, 100KB 초과 시 `fork` + `execvp("gzip")` 자동 압축 아카이빙.
* **Phase 4: 구역 B — 관리자 CLI 및 `mmap` 고속 검색기 (통합 완료)**
  * `src/log_analyzer.c`: 누적 로그 파일을 `mmap()`으로 매핑해 키워드를 검색하고 선택적으로 `/tmp/logwatch/reports/alert.log` (`0640`)로 저장.
  * `src/admin_cli.c`: 공유 메모리 대시보드, 메시지 큐 기반 임계치 변경 및 긴급 알람 수신.
  * `make`에서 `bin/logwatch_cli`도 함께 빌드하며, 공통 IPC 구조체와 API를 사용해 데몬과 연결.

---

## 2. 빌드 및 테스팅 방법 (Testing Guide)

### 2-1. 초기 환경 세팅 및 빌드
> **주의:** VirtualBox 공유 폴더(`/media/sf_...`)에서 실행 권한 문제가 발생할 경우 리눅스 네이티브 경로(`~/UNIX_Project`)에서 실행하세요.

```bash
# 1. 작업 디렉터리 및 ftok 키 파일 초기화 (/tmp/logwatch)
chmod +x scripts/*.sh
./scripts/setup.sh

# 2. 전체 컴파일 (Ubuntu 및 macOS 자동 감지)
make clean && make
```

### 2-2. 기본 동작 테스트 (터미널 2개 사용)

**① 터미널 1: 마스터 데몬 실행**
```bash
# 포그라운드 실행 (실시간 로그 확인용)
./bin/logwatchd

# (참고) 백그라운드 데몬 모드 실행 시: ./bin/logwatchd -d
```

**② 터미널 2: 더미 로그 발생 및 IPC 통신 확인**
```bash
# 1) 커널에 생성된 System V IPC 자원 확인 (메시지 큐, 공유 메모리, 세마포어)
ipcs -a

# 2) 실시간 더미 로그 생성기 실행 (약 5~10초 후 Ctrl+C로 중지)
./scripts/log_gen.sh

# 3) 단위 테스트 클라이언트로 메시지 큐 명령(임계치 변경/통계 조회/알람 수신) 검증
./bin/test_ipc_client
```

**③ 관리자 CLI 실행**
```bash
# 데몬이 실행 중이면 1~3번 기능도 IPC로 연결됩니다.
./bin/logwatch_cli

# 데몬 없이도 4번 메뉴의 과거 로그 검색은 사용할 수 있습니다.
```

검색 결과 저장을 선택하면 `/tmp/logwatch/reports/alert.log`를 새로 작성합니다. `scripts/setup.sh`를 먼저 실행해야 결과 디렉터리가 준비됩니다.

### 2-3. 심화 IPC 극한 상황 테스트 (동시성 & 복구 검증)
데몬(`./bin/logwatchd`)이 실행 중인 상태에서 터미널 2에 아래 명령어를 실행합니다.

```bash
# 1) 5개 프로세스 동시 공유 메모리 경합 + SIGKILL 시 SEM_UNDO 복구 + mtype 라우팅 검증
./bin/stress_ipc_test

# 2) 120KB 대량 로그 폭주 및 fork()+execvp("gzip") 자동 압축 아카이빙 검증
./scripts/stress_test.sh
```

### 2-4. 로그 파일 및 아카이브 확인 명령어
```bash
# 실시간으로 쌓이는 로그 추적
tail -f /tmp/logwatch/logs/*.log

# 백그라운드 데몬(-d) 실행 시 데몬 출력 로그 확인
tail -f /tmp/logwatch/daemon.log

# 100KB 초과로 자동 압축된(.gz) 아카이브 로그 내용 확인
zcat /tmp/logwatch/archive/web.log.*.gz | tail -n 20
```

### 2-5. 종료 및 커널 IPC 자원 정리 확인
1. 포그라운드 데몬 터미널에서 `Ctrl+C`를 누릅니다. (백그라운드 모드인 경우 `kill -TERM <데몬PID>`)
2. 종료 후 `ipcs -a`를 실행했을 때 사용하던 메시지 큐, 공유 메모리, 세마포어가 모두 삭제(`IPC_RMID`)되었는지 확인합니다.
3. 만약 강제 종료 등으로 잔여 IPC 객체가 남았다면 정리 스크립트를 실행합니다.
   ```bash
   ./scripts/cleanup.sh
   ```

---

## 3. 관리자 CLI 통합 실행 흐름
1. `./scripts/setup.sh`로 IPC 키 파일과 로그/결과 디렉터리를 준비합니다.
2. `make clean && make`로 데몬, 관리자 CLI, IPC 테스트 프로그램을 빌드합니다.
3. 터미널 1에서 `./bin/logwatchd`, 터미널 2에서 `./bin/logwatch_cli`를 실행합니다.
4. CLI의 1~3번은 실행 중인 데몬에 연결되고, 4번 로그 검색은 데몬 없이도 실행됩니다.
5. 종료 시 데몬은 SIGINT/SIGTERM 처리 과정에서 IPC 객체를 정리합니다. CLI는 공유 메모리 연결만 해제하며 서버 IPC 객체는 삭제하지 않습니다.

관리자 CLI는 데몬의 System V IPC 자원에 의존하므로, 두 프로그램은 같은 사용자 권한과 동일한 `/tmp/logwatch/ipc.key`를 기준으로 실행해야 합니다.