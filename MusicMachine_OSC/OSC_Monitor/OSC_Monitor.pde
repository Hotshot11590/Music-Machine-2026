// OSC_Monitor: shows every Music Machine message that reaches this computer.
// Run it on the computer that will run Unreal (close Unreal first: only one program
// can listen on a port). Each instrument that says hello gets a row; hits flash it.
// Use it to check the classroom Wi-Fi and everyone's MM_HOST setting before Unreal is ready.

import java.net.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

int PORT = 8000;

class Instrument {
  String id, player = "?";
  int lastSeen, lastHit, hits;
  String lastText = "";
}

LinkedHashMap<String, Instrument> instruments = new LinkedHashMap<String, Instrument>();
ArrayList<String> log = new ArrayList<String>();
String status;

void setup() {
  size(900, 600);
  try {
    final DatagramSocket socket = new DatagramSocket(PORT);
    status = "Listening on port " + PORT + "   This computer's IP: " + localIPs();
    Thread t = new Thread() {
      public void run() {
        byte[] buf = new byte[1024];
        while (true) {
          try {
            DatagramPacket p = new DatagramPacket(buf, buf.length);
            socket.receive(p);
            String id = handle(ByteBuffer.wrap(p.getData(), 0, p.getLength()), p.getAddress().getHostAddress());
            if (id != null) welcome(socket, p.getAddress(), p.getPort(), id);
          } catch (Exception e) {
            println("bad packet: " + e);
          }
        }
      }
    };
    t.setDaemon(true);
    t.start();
  } catch (Exception e) {
    status = "Can't listen on port " + PORT + " (is Unreal or another monitor running?) " + e.getMessage();
  }
  println(status);
}

// Answers a hello like the Music Machine does, so the sketch's badge (or the board) shows connected.
void welcome(DatagramSocket socket, InetAddress dest, int port, String id) {
  try {
    ByteBuffer b = ByteBuffer.allocate(256);
    String[] parts = { "/mm/welcome", ",ss", id + " (monitor)", "OSC Monitor" };
    for (String s : parts) {
      byte[] bytes = s.getBytes("UTF-8");
      b.put(bytes);
      for (int i = 0; i < 4 - bytes.length % 4; i++) b.put((byte) 0);
    }
    socket.send(new DatagramPacket(b.array(), b.position(), dest, port));
  } catch (Exception e) {
  }
}

// Returns the instrument id when the message was a hello (so it gets answered), else null.
synchronized String handle(ByteBuffer b, String from) {
  String address = readString(b);
  String types = readString(b);
  StringBuilder args = new StringBuilder();
  ArrayList<Object> values = new ArrayList<Object>();
  for (int i = 1; i < types.length(); i++) {
    char t = types.charAt(i);
    Object v = null;
    if (t == 'i') v = b.getInt();
    else if (t == 'f') v = b.getFloat();
    else if (t == 's') v = readString(b);
    values.add(v);
    args.append(' ').append(v);
  }

  String[] parts = split(address, '/');   // "", "mm", id, what
  if (parts.length != 4 || !parts[1].equals("mm")) {
    addLog(from + "  (not Music Machine)  " + address + args);
    return null;
  }
  Instrument ins = instruments.get(parts[2]);
  if (ins == null) {
    ins = new Instrument();
    ins.id = parts[2];
    instruments.put(ins.id, ins);
  }
  ins.lastSeen = millis();
  if (parts[3].equals("hello") && values.size() > 0) {
    boolean board = values.size() > 1 && "board".equals(values.get(1));
    ins.player = values.get(0) + (board ? "  (board on Wi-Fi, " + from + ")" : "  (laptop, " + from + ")");
    return ins.id;
  }
  if (parts[3].equals("hit")) {
    ins.lastHit = millis();
    ins.hits++;
  }
  ins.lastText = parts[3] + args;
  addLog(from + "  " + address + args);
  return null;
}

void addLog(String s) {
  log.add(nf(millis() / 1000.0, 1, 2) + "s  " + s);
  while (log.size() > 14) log.remove(0);
}

String readString(ByteBuffer b) {
  int start = b.position();
  while (b.get() != 0) { }
  int end = b.position() - 1;
  while (b.position() % 4 != 0) b.get();
  return new String(b.array(), b.arrayOffset() + start, end - start, StandardCharsets.UTF_8);
}

String localIPs() {
  String out = "";
  try {
    for (NetworkInterface ni : Collections.list(NetworkInterface.getNetworkInterfaces())) {
      if (!ni.isUp() || ni.isLoopback()) continue;
      for (InetAddress a : Collections.list(ni.getInetAddresses())) {
        if (a instanceof Inet4Address) out += a.getHostAddress() + "  ";
      }
    }
  } catch (Exception e) { }
  return out;
}

synchronized void draw() {
  background(20, 18, 31);
  fill(255);
  textSize(14);
  text(status, 20, 25);

  int y = 60;
  if (instruments.isEmpty()) text("No instruments yet. Start a sketch that has the MusicMachineOSC tab.", 20, y + 20);
  for (Instrument ins : instruments.values()) {
    boolean online = millis() - ins.lastSeen < 3000;
    float flash = constrain(1 - (millis() - ins.lastHit) / 300.0, 0, 1);
    fill(lerpColor(color(45, 40, 70), color(255, 220, 90), flash));
    rect(20, y, 860, 28, 6);
    fill(online ? color(92, 224, 138) : color(255, 92, 122));
    circle(36, y + 14, 12);
    fill(flash > 0.5 ? 0 : 255);
    textSize(15);
    text(ins.id + "   " + ins.player + "   hits: " + ins.hits + "   last: " + ins.lastText, 52, y + 19);
    y += 34;
  }

  fill(160);
  textSize(12);
  int ly = height - 14 * 16;
  for (String s : log) {
    text(s, 20, ly);
    ly += 16;
  }
}
