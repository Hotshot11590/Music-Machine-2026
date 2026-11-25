// OSC_Test_Sender: a pretend instrument for testing without a board.
// Keys 1 to 9 hit lanes 0 to 8 (and release them when you let go).
// Change MM_INSTRUMENT and MM_HOST in the MusicMachineOSC tab to pretend to be any instrument.

void setup() {
  size(500, 200);
  mmSetup();
}

void draw() {
  background(30);
  fill(255);
  textSize(14);
  text(mmStatus, 20, 30, width - 40, 60);
  text("Press 1 to 9 to send hits on lanes 0 to 8.", 20, 120);
}

void keyPressed() {
  if (key >= '1' && key <= '9') mmHit(key - '1', 60 + (key - '1'), 1.0);
}

void keyReleased() {
  if (key >= '1' && key <= '9') mmRelease(key - '1');
}
