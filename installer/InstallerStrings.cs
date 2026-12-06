using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Text;

namespace NativeNotesSetup
{
    internal sealed class InstallerStrings
    {
        private readonly Dictionary<string, string> english = Read("en");
        private readonly Dictionary<string, string> korean = Read("ko");
        public bool Korean { get; set; }

        public InstallerStrings()
        {
            Korean = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "ko";
        }

        private static Dictionary<string, string> Read(string lang)
        {
            var result = new Dictionary<string, string>(StringComparer.Ordinal);
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("lang." + lang))
            using (var reader = new StreamReader(stream, Encoding.UTF8))
            {
                string line;
                while ((line = reader.ReadLine()) != null)
                {
                    if (line.Length == 0) continue;
                    int equal = line.IndexOf('=');
                    if (equal < 1) throw new InvalidDataException("Malformed setup resource.");
                    result.Add(line.Substring(0, equal), line.Substring(equal + 1));
                }
            }
            return result;
        }

        public string this[string key]
        {
            get
            {
                string value;
                if (Korean && korean.TryGetValue(key, out value)) return value;
                return english.TryGetValue(key, out value) ? value : key;
            }
        }

        internal void Validate()
        {
            if (english.Count != korean.Count) throw new InvalidDataException("Setup language resource counts differ.");
            foreach (var key in english.Keys)
                if (!korean.ContainsKey(key) || String.IsNullOrWhiteSpace(english[key]) ||
                    String.IsNullOrWhiteSpace(korean[key]))
                    throw new InvalidDataException("Missing setup translation: " + key);
        }
    }
}
