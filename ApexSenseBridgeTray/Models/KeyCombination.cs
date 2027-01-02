using System;
using System.Collections.Generic;
using ApexSenseBridgeTray.Common;

namespace ApexSenseBridgeTray.Models
{
    // A key together with Ctrl, Shift and Alt that is pressed in a game.
    public sealed class KeyCombination
    {
        private const int VirtualKeyToCharacter = 2;

        private static readonly Dictionary<int, string> Names = new Dictionary<int, string>
        {
            { 0x08, "Backspace" }, { 0x0D, "Enter" }, { 0x13, "Pause" }, { 0x14, "Caps Lock" }, { 0x20, "Space" },
            { 0x21, "Page Up" }, { 0x22, "Page Down" }, { 0x23, "End" }, { 0x24, "Home" }, { 0x25, "\u2190" },
            { 0x26, "\u2191" }, { 0x27, "\u2192" }, { 0x28, "\u2193" }, { 0x2D, "Insert" }, { 0x2E, "Delete" },
            { 0x6A, "Num *" }, { 0x6B, "Num +" }, { 0x6D, "Num -" }, { 0x6E, "Num ." }, { 0x6F, "Num /" },
            { 0x90, "Num Lock" }, { 0x91, "Scroll Lock" }
        };

        // Windows virtual key code.
        public int Key { get; set; }
        public bool Ctrl { get; set; }
        public bool Shift { get; set; }
        public bool Alt { get; set; }

        internal static KeyCombination CtrlShift(int key)
        {
            return new KeyCombination { Key = key, Ctrl = true, Shift = true };
        }

        private bool IsFunctionKey { get { return Key >= 0x70 && Key <= 0x87; } }

        // A letter alone, or with Shift, is pressed all the time while somebody plays.
        internal bool IsUsable
        {
            get
            {
                return KeyName(Key) != null && (Ctrl || Alt || IsFunctionKey) &&
                    !(Alt && Key == 0x73); // Alt + F4 closes the game
            }
        }

        internal bool SameAs(KeyCombination other)
        {
            return other != null && Key == other.Key && Ctrl == other.Ctrl && Shift == other.Shift && Alt == other.Alt;
        }

        public override string ToString()
        {
            var parts = new List<string>();
            if (Ctrl) parts.Add("Ctrl");
            if (Shift) parts.Add("Shift");
            if (Alt) parts.Add("Alt");
            parts.Add(KeyName(Key) ?? "\u2026");
            return string.Join(" + ", parts);
        }

        private static string KeyName(int key)
        {
            string name;
            if (Names.TryGetValue(key, out name)) return name;
            if ((key >= 0x30 && key <= 0x39) || (key >= 0x41 && key <= 0x5A)) return ((char)key).ToString();
            if (key >= 0x60 && key <= 0x69) return "Num " + (key - 0x60);
            if (key >= 0x70 && key <= 0x87) return "F" + (key - 0x6F);
            if ((key >= 0xBA && key <= 0xC0) || (key >= 0xDB && key <= 0xDF) || key == 0xE2)
            {
                // Punctuation depends on the keyboard layout.
                uint character = NativeMethods.MapVirtualKey((uint)key, VirtualKeyToCharacter) & 0x7FFFFFFF;
                if (character > 0x20) return char.ToUpperInvariant((char)character).ToString();
            }
            return null;
        }
    }
}
