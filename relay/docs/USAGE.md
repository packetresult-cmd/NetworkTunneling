# 사용 가이드 — relay (리눅스 중계 VPS)

집 게임 PC에서 ARK 서버를 돌리되, 외부에는 **고객 소유 리눅스 VPS의 공인 IP**로 보이게
한다. 게임 포트만 중계하는 **부분 터널**이라, VPS가 죽어도 게임 PC의 인터넷은 끊기지 않는다.

- 중계 VPS: 리눅스(Ubuntu 22.04/24.04, Debian, Rocky 등), root 권한.
- 게임 PC: Windows(WireGuard 설치). 집 회선에 공인 IP가 없어도 된다.
- 종료 코드: `0` 성공 / `1` 실패 / `2` 인자 오류. 모든 명령이 `--json` 과 `--dry-run` 지원.

## 1단계 — 중계 VPS 설치

```bash
# 저장소를 받은 VPS 에서
cd relay
sudo ./install.sh                     # 의존 패키지 + 바이너리 + 기본 setup(공인 IP 자동 감지)
```

포트/IP를 지정하려면 setup 인자를 그대로 넘긴다:

```bash
sudo ./install.sh -public-ip 203.0.113.9 -udp 7777,7778,27015 -tcp 27020 -wg-port 51820
```

설치가 끝나면 **클라우드 보안그룹/OS 방화벽**에서 아래를 연다(인바운드):

- UDP `51820` (WireGuard, `-wg-port` 로 바꿨다면 그 값)
- 게임 UDP 포트: 기본 `7777, 7778, 27015`
- (쓴다면) TCP `27020` 등

> `install.sh` 없이 수동 설치: `make static` 후 `sudo install -m0755 build/relay /usr/local/bin/relay`,
> `sudo apt install wireguard-tools nftables`, 그다음 `sudo relay setup`.

## 2단계 — 게임 PC 등록

게임 PC에서 WireGuard 키쌍을 만들고 **공개키**만 VPS로 가져온다(개인키는 PC 밖으로 내보내지 않는다).

```bash
# VPS 에서
sudo relay add-peer --name gamepc --pubkey <게임 PC 공개키>
```

출력되는 `client-gamepc.conf` 를 게임 PC의 WireGuard 로 옮긴다. `PrivateKey` 자리는 게임 PC의
개인키로 채운다(앱이 자동 처리하거나, 수동이면 PC에서 만든 개인키를 넣는다).

여러 대(클러스터)라면 포트를 나눠 준다:

```bash
sudo relay add-peer --name island --pubkey <KEY1> --ports 7777,27015
sudo relay add-peer --name ragnarok --pubkey <KEY2> --ports 7779,27017
```

키를 VPS에서 즉석 생성하고 싶으면(단발 사용):

```bash
sudo relay add-peer --name gamepc --genkey      # 개인키를 한 번만 출력. 저장 안 함.
```

## 3단계 — 게임 PC에서 터널 켜기 + ARK 실행

1. 받은 `.conf` 로 WireGuard 터널을 켠다.
2. ARK 실행 인자에 `MultiHome=<게임 PC 터널 주소>`(예 `MultiHome=10.8.0.2`)를 넣는다.
   그래야 서버가 터널 주소로 바인딩되고, 목록에 VPS 공인 IP로 노출된다.

## 4단계 — 점검

```bash
relay status                 # 핸드셰이크, 포트별 패킷 수, 서비스 상태
relay check                  # VPS 쪽에서 게임 서버 A2S 응답 확인(피어 + 공인 IP 경로)
relay check --json           # 자동화/앱용
```

`check` 는 두 가지를 본다:

- **peer**: 터널 주소(예 10.8.0.2)로 직접 A2S_INFO → 게임 서버가 떠 있는지.
- **public**: VPS 공인 IP로 A2S_INFO → DNAT 경로가 정상인지(**T-04**). 여기서 응답이 오면
  바깥에서도 쿼리가 된다는 뜻이다. Steam 목록 노출은 서버 시작 후 5~10분 걸릴 수 있다.

## 평소 운영

| 하고 싶은 일 | 명령 |
|---|---|
| 상태 보기 | `relay status` |
| 서버 응답 점검 | `relay check` |
| 포트 추가/변경 | `sudo relay setup -udp 7777,7778,27015,27016` (멱등, 재실행 안전) |
| 게임 PC 추가 | `sudo relay add-peer --name <별명> --pubkey <KEY> [--ports ...]` |
| 재부팅 | 자동 복구(`ark-relay.service`). 아무것도 안 해도 된다. |

설정이 바뀌면 `setup`/`add-peer` 가 nftables 규칙을 통째로 다시 쓴다. 몇 번을 실행해도
결과가 같다(멱등).

## 제거

```bash
sudo relay uninstall            # 규칙·서비스·인터페이스 제거(키·설정은 보존)
sudo relay uninstall --purge    # 키·설정·피어까지 완전 삭제
```

`uninstall` 은 우리가 만든 것(nftables 테이블 `ark_relay`, `ark0` 인터페이스, systemd 유닛,
`/etc/sysctl.d/99-ark-relay.conf`)만 지운다. 클라우드 보안그룹의 포트 규칙은 콘솔에서 직접 지운다.

## 라이선스 (3단계 예정)

```bash
sudo relay activate ARK-XXXX-XXXX-XXXX
relay update
```

현재는 키 형식 검증 + 기기 지문 기록 + 토큰 로컬 저장까지 한다. 실제 서버 검증(Ed25519
서명 토큰, `POST /v1/activate` 등)은 라이선스 서버(기획 3단계) 연결 시 활성화된다.
**터널은 라이선스 상태와 무관하게 동작한다**(L-01) — 라이선스는 Windows 앱의 기능·업데이트만
통제한다.

## 문제 해결

- **핸드셰이크 없음**: 보안그룹 UDP(기본 51820)와 게임 PC의 WireGuard 가 켜졌는지. VPS에서 `relay status`.
- **peer 응답 OK / public 무응답**: DNAT 는 되는데 바깥에서 못 들어옴 → 보안그룹의 게임 포트,
  공인 IP 변경 여부 확인.
- **peer 무응답**: 게임 서버 미실행, `MultiHome` 미설정, 또는 게임 PC 방화벽.
- **`nft`/`wg` 없음**: `install.sh` 를 다시 실행하거나 `wireguard-tools`·`nftables` 를 설치.
- **무엇이 바뀌는지 먼저 보고 싶다**: 모든 명령에 `--dry-run` 을 붙이면 실행 없이 출력만 한다.

## 보안 주의

- `server.key` 와 게임 PC `.conf`(개인키 포함)는 비밀이다. 저장소/메신저에 올리지 않는다.
- VPS 비밀번호·SSH 키·WireGuard 개인키는 라이선스 서버로 전송되지 않는다(L-02).
- 키를 새로 만들면(`setup -regenerate`) 기존 게임 PC 설정은 더 이상 동작하지 않는다(재배포 필요).
