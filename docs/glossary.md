# NativeNotes UI glossary (Korean / English)

This glossary defines the terminology for the English UI. Use the product terms consistently; capitalize menu items in title case and sentences in sentence case. Keep the accelerator suffix after a tab, keyboard combinations, file extensions, and all placeholders intact.

| 한국어 | English | Usage |
|---|---|---|
| 보관함 | Vault | Folder containing notes; not a drive or database. |
| 노트 | Note | Markdown note; use file/document for generic text files. |
| 백링크 | Backlinks | Notes that link to the current note. |
| 개요 | Outline | Heading tree. |
| 로컬 그래프 | Local graph | Graph of connected notes. |
| 그래프 | Graph | Right-panel tab. |
| 읽기 화면 | Reading view | Rendered Markdown; menu: Toggle Reading View. |
| 편집 화면 | Editing view | Source editor. |
| 분할 / 화면 분할 | Split / Split View | Two panes, not a second window. |
| 오른쪽 패널 | Right panel | Backlinks, Outline, Graph. |
| 편집 창 | Editor pane | One pane of the split editor. |
| 자동 줄바꿈 | Word wrap | Not line ending conversion. |
| 문법 강조 / 하이라이트 | Syntax highlighting | Code or language highlighting. |
| 집중 편집 | Focus mode | Menu: Focus Mode. |
| 항상 위에 표시 | Always on top | Menu: Always on Top. |
| 탭 고정 / 고정 해제 | Pin tab / Unpin tab | State: Pinned. |
| 태그로 검색 | Search by Tag | Tag search command. |
| 전체 보관함 검색 | Search Vault | Search note contents, distinct from Find. |
| 찾기 / 다음 찾기 | Find / Find Next | Current note. |
| 바꾸기 | Replace | Replace All for all matches. |
| 대소문자 구분 | Match case | Find option. |
| 단어만 찾기 | Match whole word | Find option. |
| 정규식 | Regular expression | Regex when space is limited. |
| 줄로 이동 | Go to Line | Standard editor command. |
| 줄바꿈 형식 | Line endings | CRLF/LF/CR. |
| 인코딩 | Encoding | Do not translate encoding names. |
| 새 파일 | New File | Generic untitled document. |
| 새 노트 | New Note | New notes in the Vault. |
| 다른 이름으로 저장 | Save As | Use Save a Copy for a copy. |
| 읽기 전용 | Read-only | Status indicator. |
| 수정됨 | Modified | Unsaved document status. |
| 휴지통 | Recycle Bin | Windows terminology. |
| 설정 | Settings | Settings dialog. |
| 일반 | General | Settings category. |
| 파일·보관함 | Files and Vault | Settings category. |
| 웹 검색 | Web Search | Settings category. |
| 표시 언어 | Display language | System default / Korean / English. |
| 밝게 / 어둡게 | Light / Dark | Theme brightness. |
| 기본값 | Default | Restore defaults in settings. |
| 확인 / 취소 / 적용 | OK / Cancel / Apply | Standard dialog buttons. |
| 작업 복구 | Recover Work | Unsaved session recovery. |
| 단축키 | Keyboard Shortcuts | Help dialog. |
| 디버그 정보 | Debug Info | Copy Debug Info. |
| 색인 | Index | Use Indexing when running. |
| 끊긴 링크 | Missing note / Broken link | Missing note in navigation dialog; broken link for the reference. |
| 이미지 뷰어 | Image viewer | Windows default app by default. |
| 참고 / 팁 / 경고 | Note / Tip / Warning | Callout titles. |

## Translation rules

- Keep mnemonic markers and their intended key letters separate from actual shortcuts; e.g. `&File`, `Se&ttings`.
- Keep all shortcut combinations and the exact `\t` accelerator suffix. Do not change accelerator IDs.
- Keep `{0}`, `{1}`, `{q}`, `%s`, `%zu`, and other substitution tokens. Preserve regex examples and escape sequences.
- Use short action labels when space is limited (e.g. Previous, Next, Replace, All, Find).
- Names supplied by users, paths, note contents, language identifiers and technical format names are not translated.
- Longer guidance should wrap; owner-drawn controls must measure the actual translated text.
