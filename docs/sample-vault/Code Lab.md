# Code Lab

Short and harmless examples for previewing syntax colors.

#code #project/field-atlas

## Python

```python
def summarize(stations):
    """Return a sorted list of unique station names."""
    return sorted(set(stations))

stations = ["ridge", "lake", "meadow", "ridge"]
print(summarize(stations))
```

## JavaScript

```javascript
const note = { title: "Field Atlas", complete: 3, total: 5 };
const progress = Math.round(100 * note.complete / note.total);
console.log(`Progress: ${progress}%`);
```

## C++

```cpp
#include <iostream>

int main() {
    const int stations = 3;
    std::cout << "Stations: " << stations << '\n';
    return 0;
}
```

Inline code: `Ctrl+Shift+F` searches the vault.

Related: [[Project Map]] · [[Start Here]]
