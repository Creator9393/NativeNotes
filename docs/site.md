# NativeNotes 소개 사이트

## 파일 구성과 로컬 확인

```text
site/
├── index.html
├── styles.css
├── script.js
└── images/
    ├── hero.png
    ├── editor.png
    ├── reading.png
    ├── graph.png
    ├── themes.png
    ├── og.png
    └── favicon.ico
```

`site/index.html`을 더블클릭하면 기본 브라우저에서 열립니다. 브라우저의
표시 언어에 맞춰 시작하며, 상단의 한국어·English 버튼으로 전환할 수
있습니다. 밝은 테마와 어두운 테마는 시스템 설정을 따릅니다.
최신 공개 릴리스 버전을 불러오지 못하면 GitHub 릴리스에서 확인하라는
문구가 표시됩니다.

## 앱 화면

[예시 보관함](sample-vault/Start%20Here.md)에서 촬영한 998×785 PNG를
사용합니다. 각 화면을 누르면 새 탭에서 원본 PNG가 열립니다.

| 파일 | 표시 위치와 내용 |
| --- | --- |
| `hero.png` | 첫 화면의 Project Map 읽기 화면과 로컬 그래프 |
| `editor.png` | 화면 분할에서 왼쪽에 읽기 화면, 오른쪽에 코드 편집 화면 |
| `reading.png` | 예시 노트 읽기 화면의 태그·콜아웃·체크리스트 |
| `graph.png` | `Start Here`의 위키링크와 로컬 그래프 |
| `themes.png` | 라이트 테마에서 읽기 화면과 로컬 그래프 |

다음에 캡처를 교체할 때 `index.html`의 이미지 크기와 한·영 대체 텍스트도
함께 확인합니다. `og.png`는 첫 화면 스크린샷과 NativeNotes 이름을 담은
1200×630 공유 이미지입니다.

## Cloudflare Pages 연결

1. NativeNotes GitHub 저장소의 기본 브랜치에 `site/`가 올라가 있는지 확인합니다.
2. Cloudflare 대시보드에서 **Workers & Pages**로 이동합니다. **Create application**
   화면에서 **Pages**를 선택하고 **Import an existing Git repository**를 엽니다.
3. `Creator9393/NativeNotes` 저장소를 선택하고 프로젝트 이름을 `nativenotes`로
   지정합니다. 이름을 사용할 수 있으면 `nativenotes.pages.dev`가 배정됩니다.
4. 배포 설정에서 아래 값을 입력하고 배포합니다.

   | 항목 | 값 |
   | --- | --- |
   | Production branch | `main` 또는 실제 기본 브랜치 |
   | Framework preset | None |
   | Root directory | 비워 두기 |
   | Build command | 비워 두기. 입력이 필요하면 `exit 0` |
   | Build output directory | `site` |

5. 배정된 주소에서 한국어·English, 모바일 너비, 시스템 라이트·다크 전환을
   확인합니다. 설치판과 포터블 버튼은 릴리스 페이지를 열며,
   방문자가 Assets에서 원하는 파일을 고릅니다. 정식 릴리스가 아직 없으면
   사이트는 공개 베타를 조회하여 해당 태그 페이지로 연결합니다.
6. 프로젝트에 다른 주소가 배정되면 `index.html`의 canonical, OG URL, OG 이미지
   URL을 그 주소로 맞춥니다. GitHub에 공개 릴리스를 만들고 설치판과 포터블 ZIP을
   첨부하면 버전과 다운로드 항목을 확인할 수 있습니다.

[Cloudflare 정적 HTML 배포 가이드](https://developers.cloudflare.com/pages/framework-guides/deploy-anything/)
· [GitHub 최신 릴리스 API 문서](https://docs.github.com/en/rest/releases/releases#get-the-latest-release)
