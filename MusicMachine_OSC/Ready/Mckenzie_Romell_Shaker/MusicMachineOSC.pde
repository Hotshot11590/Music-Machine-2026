// MusicMachineOSC: sends your instrument's notes to the Music Machine (Unreal) over Wi-Fi.
//
// HOW TO ADD IT TO YOUR SKETCH (no library to install):
//   1. Copy this file into your sketch folder. It shows up as a new tab.
//   2. Change the SETTINGS below.
//   3. Add   mmSetup();   as the last line of your setup().
//   4. Add   mmHit(lane, midiNote, velocity);   where your sketch starts a note.
//      If your instrument holds notes, also add   mmRelease(lane);   where a note stops.
//   OSC_GUIDE.md says exactly where these lines go in your sketch.
//
// Your sketch keeps working exactly as before. This tab only SENDS messages.
//
// Messages sent (OSC over UDP):
//   /mm/<instrument>/hit      int lane, int midiNote, float velocity (0 to 1)
//   /mm/<instrument>/release  int lane
//   /mm/<instrument>/hello    string playerName     (once a second, so Unreal knows you're connected)

import java.net.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;

// ---------- SETTINGS ----------
String  MM_INSTRUMENT = "shaker";          // your instrument id from OSC_GUIDE.md (lowercase, no spaces)
String  MM_PLAYER     = "Romell McKenzie";     // your name, shown on the big screen
// IP address of the Unreal computer. "255.255.255.255" (broadcast) finds it on the same Wi-Fi with
// no setup; if your network blocks that, put the IP shown on the Music Machine screen here.
// Use "127.0.0.1" if Unreal runs on this same computer.
String  MM_HOST       = "255.255.255.255";
int     MM_PORT       = 8000;            // Unreal listens on this port
boolean MM_PRINT      = true;            // print each hit/release in the console
// ------------------------------

DatagramSocket mmSocket;
InetAddress    mmAddress;
String         mmStatus = "Music Machine: not started (call mmSetup() in setup)";

void mmSetup() {
  try {
    mmSocket  = new DatagramSocket();
    mmSocket.setBroadcast(true);
    mmAddress = InetAddress.getByName(MM_HOST);
  } catch (Exception e) {
    mmSocket = null;
    mmStatus = "Music Machine: can't use address " + MM_HOST + " (" + e.getMessage() + ")";
    println(mmStatus);
    return;
  }
  mmStatus = "Music Machine: sending '" + MM_INSTRUMENT + "' to " + MM_HOST + ":" + MM_PORT;
  println(mmStatus);

  // Say hello once a second in the background.
  java.util.Timer timer = new java.util.Timer(true);
  timer.scheduleAtFixedRate(new java.util.TimerTask() {
    public void run() {
      mmSend("hello", "s", new Object[] { MM_PLAYER });
    }
  }, 0, 1000);
}

// A note started. lane = which button/pad/string (0, 1, 2, ...),
// midiNote = the pitch as a MIDI number (-1 if your instrument has no pitch),
// velocity = how hard, 0.0 to 1.0 (use 1.0 if you don't measure it).
void mmHit(int lane, int midiNote, float velocity) {
  velocity = constrain(velocity, 0, 1);
  mmSend("hit", "iif", new Object[] { lane, midiNote, velocity });
  if (MM_PRINT) println("mm hit  lane " + lane + "  note " + midiNote + "  vel " + nf(velocity, 1, 2));
}

// A held note stopped (only needed for instruments that hold notes).
void mmRelease(int lane) {
  mmSend("release", "i", new Object[] { lane });
  if (MM_PRINT) println("mm release  lane " + lane);
}

// ---------- the OSC details (no need to change anything below) ----------

void mmSend(String what, String types, Object[] args) {
  if (mmSocket == null) return;
  try {
    ByteBuffer b = ByteBuffer.allocate(512);   // OSC numbers are big-endian, ByteBuffer's default
    mmPutString(b, "/mm/" + MM_INSTRUMENT + "/" + what);
    mmPutString(b, "," + types);
    for (int i = 0; i < types.length(); i++) {
      char t = types.charAt(i);
      if (t == 'i') b.putInt((Integer) args[i]);
      else if (t == 'f') b.putFloat((Float) args[i]);
      else if (t == 's') mmPutString(b, (String) args[i]);
    }
    mmSocket.send(new DatagramPacket(b.array(), b.position(), mmAddress, MM_PORT));
  } catch (Exception e) {
    mmStatus = "Music Machine: send failed (" + e.getMessage() + ")";
  }
}

// OSC strings end with a zero byte and are padded with zeros to a multiple of 4 bytes.
void mmPutString(ByteBuffer b, String s) {
  byte[] bytes = s.getBytes(StandardCharsets.UTF_8);
  b.put(bytes);
  int pad = 4 - (bytes.length % 4);
  for (int i = 0; i < pad; i++) b.put((byte) 0);
}
