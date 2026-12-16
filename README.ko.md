# NativeNotes (네이티브 노트)

**NativeNotes**는 로컬 노트를 위한 가볍고 네이티브 방식의 Windows용
마크다운·텍스트 편집기입니다. 노트는 일반 폴더에 파일로 보관하며,
계정이나 클라우드 서비스 없이 사용할 수 있습니다.

[English README](README.md) · [GitHub](https://github.com/Creator9393/NativeNotes)
· [홈페이지](https://nativenotes.pages.dev/) · [Microsoft Store](https://apps.microsoft.com/detail/9N6R9GBNQ1K4)

## 주요 기능

- 네이티브 C++ 편집기, 문법 강조, 마크다운 편집·읽기 화면
- 보관함, 탭 고정, 화면 분할, 작업 및 세션 복구
- 위키링크, 백링크, 계층형 태그, 개요, 로컬 방사형 그래프
- 표, 콜아웃, 체크박스, 이미지 첨부, 코드 블록 문법 강조
- 밝게·어둡게 12개 테마 조합, 한국어·영어 표시 언어
- 보관함 전체 검색, 파일 끌어다 놓기, 이미지 붙여넣기
- 대용량 파일 보호, 인코딩 감지, 로컬 작업 복구

## 스크린샷

![읽기 화면과 로컬 그래프](site/images/hero.png)

| 화면 분할 | 로컬 그래프 | 라이트 테마 |
|---|---|---|
| ![화면 분할](site/images/editor.png) | ![로컬 그래프](site/images/graph.png) | ![라이트 테마](site/images/themes.png) |

## 설치 및 포터블

**가장 쉬운 방법:** [Microsoft Store에서 받기](https://apps.microsoft.com/detail/9N6R9GBNQ1K4) — SmartScreen 경고가 없고 업데이트도 자동입니다.

또는 [GitHub Releases](https://github.com/Creator9393/NativeNotes/releases)에서
Windows x64 설치 프로그램 또는 포터블 ZIP을 받으세요.

- **설치판:** 기본 사용자별 설치로 관리자 권한을 요구하지 않습니다.
  바로가기, Win+R 등록, 연결 프로그램, 우클릭 메뉴를 선택할 수 있습니다.
  기존 기본 앱을 강제로 변경하지 않습니다.
- **포터블:** ZIP 압축을 풀고 `NativeNotes.exe`를 실행합니다.
  실행 파일 옆의 `NativeNotes.portable` 마커를 유지하면
  `NativeNotes-data` 폴더에 별도 설정과 세션을 저장합니다.
  시스템 연결을 자동 등록하지 않습니다.
- **제거:** Windows 설치된 앱 화면에서 제거합니다. 기본값은 사용자 노트와
  설정 보존이며, 설치 프로그램이 변경한 레지스트리 값을 백업에서 복원합니다.

개발용 빌드는 코드 서명이 없습니다. Windows SmartScreen에서 알 수 없는
게시자 경고가 표시될 수 있습니다. 다운로드 출처와 무결성을 확인하고
신뢰하지 않는 파일은 실행하지 마세요. Windows 보안을 끌 필요는 없습니다.

[상세 설치 안내](docs/install.md)

## 단축키 요약

| 기능 | 단축키 |
| --- | --- |
| 새 노트 | Ctrl+N / Ctrl+T |
| 파일 열기 | Ctrl+O |
| 저장 / 모두 저장 | Ctrl+S / Ctrl+Shift+S |
| 찾기 / 바꾸기 | Ctrl+F / Ctrl+H |
| 보관함 전체 검색 | Ctrl+Shift+F |
| 굵게 | Ctrl+B |
| 화면 분할 | Ctrl+\ |
| 다음 / 이전 탭 | Ctrl+Tab / Ctrl+Shift+Tab |
| 설정 | Ctrl+, |
| 단축키 목록 | F1 |

## 업데이트와 개인정보

도움말에서 업데이트를 확인할 수 있습니다. 선택형 주간 자동 확인은 공개
GitHub 릴리스 정보만 조회하며 노트나 설정을 전송하거나 업데이트를
자동 설치하지 않습니다. 노트, 검색 색인, 세션은 로컬에 저장합니다.

## 소스에서 빌드

[빌드 안내](docs/build.md)를 참고하세요. `build.cmd package`를 실행하면
Windows x64 본체와 설치 프로그램, 포터블 ZIP을 생성합니다.

[실행 성능 실측](docs/benchmark.md)에서 격리 실행 및 파일 열기 측정 기준과 결과를 확인할 수 있습니다.

## 자주 묻는 질문

**여러 컴퓨터에서 같이 쓰려면?**
노트는 일반 .md 파일이라, 보관함 폴더를 OneDrive·Google Drive·Dropbox 같은 동기화 폴더 안에 두면 여러 컴퓨터에서 같은 노트를 쓸 수 있습니다.

**옵시디언 보관함을 그대로 열 수 있나요?**
네. .md 파일과 [[위키링크]]를 그대로 읽습니다. 옵시디언 플러그인 기능은 지원하지 않습니다.

**Mac이나 Linux에서도 되나요?**
현재는 Windows 10/11 전용입니다.

**SmartScreen 경고가 뜨는데 안전한가요?**
아직 코드 서명을 하지 않아서 뜨는 경고입니다. 소스는 GitHub에 공개되어 있고, 릴리스의 SHA-256 해시로 파일을 확인할 수 있습니다.

**인터넷에 연결되나요?**
업데이트 확인(설정에서 끌 수 있음) 외에는 인터넷을 사용하지 않습니다. 노트는 어디에도 업로드되지 않습니다.

**노트를 백업하려면?**
보관함 폴더를 그대로 복사하면 됩니다.

## 라이선스 및 후원

NativeNotes는 [MIT 라이선스](LICENSE)를 사용합니다.
Scintilla, Lexilla, Tabler Icons는 [제3자 라이선스 고지](THIRD-PARTY-NOTICES.md)를 참고하세요.

NativeNotes가 유용했다면 [Ko-fi에서 Ryui 후원하기](https://ko-fi.com/creator9393)를 이용해 주세요.
