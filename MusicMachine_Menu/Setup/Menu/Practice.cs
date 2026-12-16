// PRACTICE: play any instrument on the computer keyboard. The menu pretends to be that instrument's board: it sends the
// game the same messages the boards send over Wi-Fi (see MusicMachineWiFi.h), only to this computer.
using System;
using System.Collections.Generic;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using System.Windows.Input;

namespace MusicMachineMenu
{
    class Instrument
    {
        public string Id, Name, About; public string[] Lanes; public int[] Notes; public bool Frets;
        public static readonly Key[] Keys = { Key.A, Key.S, Key.D, Key.F, Key.G, Key.H, Key.J };
        public const Key Strum = Key.J;      // bass only: hold A S D like the frets, J strums

        // same order, ids and lanes as Setup\InstrumentLanes.ini
        public static readonly Instrument[] All = {
            new Instrument { Id = "drums", Name = "DRUMS", About = "4 pads", Lanes = new[] { "Crash", "Hat", "Hi Tom", "Lo Tom" }, Notes = new[] { 49, 46, 50, 45 } },
            new Instrument { Id = "bass", Name = "BASS", About = "Hold the frets, then strum", Frets = true, Lanes = new[] { "Fret 1", "Fret 2", "Fret 3" }, Notes = new[] { 28, 31, 33, 36, 35, 30, 38, 40 } },
            new Instrument { Id = "glock", Name = "GLOCK", About = "3 moles", Lanes = new[] { "Mole 1", "Mole 2", "Mole 3" }, Notes = new[] { -1, -1, -1 } },
            new Instrument { Id = "theremin", Name = "THEREMIN", About = "One long lane", Lanes = new[] { "Play" }, Notes = new[] { -1 } },
            new Instrument { Id = "piano", Name = "PIANO", About = "7 chord buttons", Lanes = new[] { "D", "E", "F#", "G", "A", "B", "C#" }, Notes = new[] { 62, 64, 66, 67, 57, 59, 61 } },
            new Instrument { Id = "viola", Name = "VIOLA", About = "Low, mid and high", Lanes = new[] { "Low", "Mid", "High" }, Notes = new[] { -1, -1, -1 } },
            new Instrument { Id = "violin", Name = "VIOLIN", About = "4 strings", Lanes = new[] { "G", "D", "A", "E" }, Notes = new[] { 55, 62, 69, 76 } },
            new Instrument { Id = "shaker", Name = "SHAKER", About = "Shake or hold", Lanes = new[] { "Shake", "Hold" }, Notes = new[] { -1, -1 } },
            new Instrument { Id = "player9", Name = "GUITAR", About = "Low, mid and high", Lanes = new[] { "Low", "Mid", "High" }, Notes = new[] { -1, -1, -1 } },
        };

        // what to press, as key / meaning pairs
        public List<KeyValuePair<string, string>> KeyList()
        {
            var l = new List<KeyValuePair<string, string>>();
            for (int i = 0; i < Lanes.Length; i++) l.Add(new KeyValuePair<string, string>(Keys[i].ToString(), Lanes[i]));
            if (Frets) l.Add(new KeyValuePair<string, string>(Strum.ToString(), "Strum"));
            return l;
        }
    }

    class KeyboardPlayer : IDisposable
    {
        readonly UdpClient udp = new UdpClient(); readonly int port; readonly string kind; readonly Timer hello;
        readonly Dictionary<Key, int> down = new Dictionary<Key, int>();     // key held -> the lane it is playing
        int frets; bool closed;
        public Instrument Now { get; private set; }

        // "board" makes the game play the hit sounds itself, as it does for the real boards
        public KeyboardPlayer(int port, Instrument first, bool hitSounds)
        {
            this.port = port; kind = hitSounds ? "board" : "keyboard"; Now = first;
            Join();
            // on its own thread: while the window is busy drawing, the game would think the player left (after 3 seconds)
            hello = new Timer(_ => Hello(), null, 1000, 1000);
        }
        public void Change(Instrument next) { Silence(); Now = next; Join(); }
        public void Dispose() { hello.Dispose(); Silence(); lock (udp) { closed = true; udp.Close(); } }
        void Hello() { Send("hello", "Keyboard", kind); }
        void Join() { Hello(); Send("release", 0); }      // the release tells the game that this player lets go of notes
        public void Silence() { foreach (int lane in down.Values) Send("release", lane); down.Clear(); frets = 0; }

        // true if the key belongs to the instrument being practiced
        public bool Press(Key key, bool isDown)
        {
            if (Now.Frets && key == Instrument.Strum) { Play(key, isDown, frets); return true; }
            int i = Array.IndexOf(Instrument.Keys, key);
            if (i < 0 || i >= Now.Lanes.Length) return false;
            if (!Now.Frets) Play(key, isDown, i);
            else if (isDown) frets |= 1 << i;
            else frets &= ~(1 << i);
            return true;
        }
        void Play(Key key, bool isDown, int lane)
        {
            int was;
            if (isDown) { if (down.ContainsKey(key)) return; down[key] = lane; Send("hit", lane, Now.Notes[lane], 1.0f); }
            else if (down.TryGetValue(key, out was)) { down.Remove(key); Send("release", was); }
        }

        // OSC over UDP: address, type letters, then the values; text padded to 4 bytes, numbers big-endian
        void Send(string what, params object[] values)
        {
            var b = new List<byte>(64); string types = ",";
            foreach (var v in values) types += v is int ? "i" : v is float ? "f" : "s";
            Text(b, "/mm/" + Now.Id + "/" + what); Text(b, types);
            foreach (var v in values)
            {
                if (v is string) { Text(b, (string)v); continue; }
                var n = v is int ? BitConverter.GetBytes((int)v) : BitConverter.GetBytes((float)v);
                Array.Reverse(n); b.AddRange(n);
            }
            try { lock (udp) if (!closed) udp.Send(b.ToArray(), b.Count, "127.0.0.1", port); } catch (SocketException) { }   // the game isn't listening yet
        }
        static void Text(List<byte> b, string s) { b.AddRange(Encoding.ASCII.GetBytes(s)); for (int i = 4 - s.Length % 4; i > 0; i--) b.Add(0); }
    }
}
