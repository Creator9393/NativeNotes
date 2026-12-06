namespace NativeNotesSetup
{
    // Explorer and Default Apps captions (separate from registry behavior).
    internal static class RegistryIntegrationStrings
    {
        internal static string Open(bool korean) { return korean ? "NativeNotes로 열기" : "Open with NativeNotes"; }
        internal static string Description(bool korean) { return korean ? "마크다운 및 텍스트 노트 편집기" : "Markdown and text note editor"; }
        internal static string Document(bool korean) { return korean ? "NativeNotes 문서" : "NativeNotes document"; }
    }
}
