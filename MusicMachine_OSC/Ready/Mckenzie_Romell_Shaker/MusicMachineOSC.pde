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
// Your sketch keeps working exactly as before. A small badge in the bottom-right corner shows
// whether the Music Machine can hear you (green = connected).
//
// Messages sent (OSC over UDP):
//   /mm/<instrument>/hit      int lane, int midiNote, float velocity (0 to 1)
//   /mm/<instrument>/release  int lane
//   /mm/<instrument>/hello    string playerName     (once a second; the Music Machine answers /mm/welcome)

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
boolean MM_BADGE      = true;            // show the connection badge in the corner of your window
// ------------------------------

DatagramSocket mmSocket;
InetAddress    mmAddress;                // where hits go: MM_HOST until the Music Machine answers
volatile InetAddress mmServer = null;    // the Music Machine, once it has answered
volatile long  mmLastWelcome = 0;
volatile long  mmLastSent = 0;
volatile String mmLabel = "";
volatile String mmProblem = "";
String         mmStatus = "Music Machine: not started (call mmSetup() in setup)";

void mmSetup() {
  try {
    mmSocket  = new DatagramSocket();
    mmSocket.setBroadcast(true);
    mmSocket.setSoTimeout(500);
    mmAddress = InetAddress.getByName(MM_HOST);
  } catch (Exception e) {
    mmSocket = null;
    mmStatus = "Music Machine: can't use address " + MM_HOST + " (" + e.getMessage() + ")";
    println(mmStatus);
    return;
  }
  mmStatus = "Music Machine: looking for it as '" + MM_INSTRUMENT + "'...";
  println(mmStatus);
  if (MM_BADGE) registerMethod("draw", new MMBadge());

  // Say hello once a second in the background, and listen for the answer.
  java.util.Timer timer = new java.util.Timer(true);
  timer.scheduleAtFixedRate(new java.util.TimerTask() {
    public void run() {
      mmHello();
    }
  }, 0, 1000);
  Thread listener = new Thread(new Runnable() {
    public void run() {
      mmListen();
    }
  });
  listener.setDaemon(true);
  listener.start();
}

// A note started. lane = which button/pad/string (0, 1, 2, ...),
// midiNote = the pitch as a MIDI number (-1 if your instrument has no pitch),
// velocity = how hard, 0.0 to 1.0 (use 1.0 if you don't measure it).
void mmHit(int lane, int midiNote, float velocity) {
  velocity = constrain(velocity, 0, 1);
  mmSend(mmTarget(), "hit", "iif", new Object[] { lane, midiNote, velocity });
  mmLastSent = millis();
  if (MM_PRINT) println("mm hit  lane " + lane + "  note " + midiNote + "  vel " + nf(velocity, 1, 2));
}

// A held note stopped (only needed for instruments that hold notes).
void mmRelease(int lane) {
  mmSend(mmTarget(), "release", "i", new Object[] { lane });
  if (MM_PRINT) println("mm release  lane " + lane);
}

// true while the Music Machine is answering.
boolean mmConnected() {
  return mmServer != null && millis() - mmLastWelcome < 4000;
}

// ---------- the details (no need to change anything below) ----------

InetAddress mmTarget() {
  InetAddress server = mmServer;
  return mmConnected() && server != null ? server : mmAddress;
}

// Hello goes to MM_HOST and, until the Music Machine answers, to every network's broadcast
// address too (some computers only send 255.255.255.255 out of one network adapter).
void mmHello() {
  Object[] args = new Object[] { MM_PLAYER };
  if (mmConnected()) {
    mmSend(mmServer, "hello", "s", args);
    return;
  }
  mmSend(mmAddress, "hello", "s", args);
  if (!MM_HOST.equals("255.255.255.255")) return;
  try {
    java.util.Enumeration<NetworkInterface> nets = NetworkInterface.getNetworkInterfaces();
    while (nets.hasMoreElements()) {
      NetworkInterface n = nets.nextElement();
      if (!n.isUp() || n.isLoopback()) continue;
      for (InterfaceAddress a : n.getInterfaceAddresses()) {
        if (a.getBroadcast() != null) mmSend(a.getBroadcast(), "hello", "s", args);
      }
    }
  } catch (Exception e) { }
  mmSend(InetAddress.getLoopbackAddress(), "hello", "s", args);   // Unreal on this same computer
}

void mmListen() {
  byte[] buf = new byte[512];
  boolean wasConnected = false;
  while (true) {
    try {
      DatagramPacket p = new DatagramPacket(buf, buf.length);
      mmSocket.receive(p);
      String text = new String(p.getData(), 0, p.getLength(), StandardCharsets.UTF_8);
      if (text.startsWith("/mm/welcome")) {
        mmServer = p.getAddress();
        mmLastWelcome = millis();
        String[] parts = text.split("\0+");
        if (parts.length >= 3) mmLabel = parts[2];
        mmProblem = "";
      } else if (text.startsWith("/mm/unknown")) {
        mmProblem = "The Music Machine doesn't know '" + MM_INSTRUMENT + "': check MM_INSTRUMENT";
      }
    } catch (SocketTimeoutException e) {
    } catch (Exception e) {
      if (mmSocket == null || mmSocket.isClosed()) return;
    }
    boolean now = mmConnected();
    if (now != wasConnected || (!now && mmProblem.length() > 0 && !mmStatus.equals("Music Machine: " + mmProblem))) {
      mmStatus = now ? "Music Machine: CONNECTED as " + mmLabel + " (" + mmServer.getHostAddress() + ")"
             : mmProblem.length() > 0 ? "Music Machine: " + mmProblem
             : "Music Machine: lost the connection, looking again...";
      println(mmStatus);
      wasConnected = now;
    }
  }
}

void mmSend(InetAddress dest, String what, String types, Object[] args) {
  if (mmSocket == null || dest == null) return;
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
    mmSocket.send(new DatagramPacket(b.array(), b.position(), dest, MM_PORT));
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

// The badge in the bottom-right corner, drawn after your draw().
public class MMBadge {
  public void draw() {
    boolean ok = mmConnected();
    String label = ok ? "Music Machine: " + mmLabel
                 : mmProblem.length() > 0 ? "Music Machine: wrong instrument id"
                 : "Music Machine: searching...";
    pushStyle();
    pushMatrix();
    resetMatrix();
    textSize(12);
    textAlign(LEFT, CENTER);
    float w = textWidth(label) + 34, h = 22, x = width - w - 8, y = height - h - 8;
    noStroke();
    float flash = constrain(1 - (millis() - mmLastSent) / 200.0, 0, 1);
    fill(lerpColor(color(20, 20, 30, 210), color(80, 80, 120, 230), flash));
    rect(x, y, w, h, 11);
    boolean blink = (millis() / 400) % 2 == 0;
    fill(ok ? color(60, 220, 110) : (mmProblem.length() > 0 ? color(240, 70, 70) : (blink ? color(250, 180, 50) : color(120, 90, 30))));
    ellipse(x + 13, y + h / 2, 10, 10);
    fill(255);
    text(label, x + 24, y + h / 2 - 1);
    popMatrix();
    popStyle();
  }
}
