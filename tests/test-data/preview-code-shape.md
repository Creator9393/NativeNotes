# 코드 조각

자주 쓰는 코드를 모아 두는 노트.

## Python - 파일 목록 출력

```python
from pathlib import Path

def list_notes(folder: str) -> list[str]:
    """폴더 안의 마크다운 파일 이름을 반환"""
    return sorted(p.name for p in Path(folder).glob("*.md"))

for name in list_notes("./notes"):
    print(name)
```

## JavaScript - 오늘 날짜

```javascript
const today = new Date().toLocaleDateString("ko-KR");
console.log(`오늘은 ${today}`);
```

## C++ - Hello

```cpp
#include <iostream>

int main() {
    std::cout << "Hello, NativeNotes!" << std::endl;
    return 0;
}
```

인라인 코드도 됩니다: `Ctrl+Shift+F`로 보관함 전체 검색.

관련: [[회의 메모]]
