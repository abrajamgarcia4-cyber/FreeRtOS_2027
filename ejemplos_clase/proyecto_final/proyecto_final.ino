#include <Wire.h> //v3
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_NeoPixel.h>

// --- CONFIGURACIÓN DE PINES Y PANTALLA ---
#define I2C_SDA 8
#define I2C_SCL 9
#define sw1_PIN 10      // Inicio / Pausa / Reinicio
#define sw2_PIN 11      // Botón de Acción (Golpear pelota)
#define PWM_PIN 12      // Pin del Buzzer Pasivo
#define LED_PIN 13      // Pin de datos WS2812B
#define NUM_LEDS 24     // Cantidad de LEDs

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// --- ESTRUCTURA PARA ANTIRREBOTE Y DETECCIÓN DE FLANCO ---
struct Button {
  uint8_t pin;
  bool lastReading;
  bool stableState;
  bool pressedEvent;
  unsigned long lastDebounceTime;
};

Button btnSW1 = {sw1_PIN, HIGH, HIGH, false, 0};
Button btnSW2 = {sw2_PIN, HIGH, HIGH, false, 0};

const unsigned long DEBOUNCE_DELAY = 35; // ms

// --- NOTAS MUSICALES ---
#define NOTE_C4  262
#define NOTE_D4  294
#define NOTE_E4  330
#define NOTE_F4  349
#define NOTE_G4  392
#define NOTE_A4  440
#define NOTE_B4  494
#define NOTE_C5  523
#define NOTE_D5  587
#define NOTE_E5  659
#define NOTE_F5  698
#define NOTE_G5  784
#define NOTE_A5  880
#define NOTE_C6  1047
#define REST     0

// Melodías
const int introMelody[] = { NOTE_C4, NOTE_E4, NOTE_G4, NOTE_C5, NOTE_G4, NOTE_E4, NOTE_D4, NOTE_F4, NOTE_A4, NOTE_D5, NOTE_A4, NOTE_F4 };
const int introDurations[] = { 150, 150, 150, 300, 150, 150, 150, 150, 150, 300, 150, 150 };
const int introLen = sizeof(introMelody) / sizeof(introMelody[0]);

const int gameMelody[] = { NOTE_E5, REST, NOTE_E5, REST, NOTE_C5, NOTE_E5, NOTE_G5, REST, NOTE_G4, REST };
const int gameDurations[] = { 100, 50, 100, 50, 100, 100, 150, 50, 150, 100 };
const int gameLen = sizeof(gameMelody) / sizeof(gameMelody[0]);

const int gameOverMelody[] = { NOTE_C5, REST, NOTE_G4, REST, NOTE_E4, REST, NOTE_A4, NOTE_B4, NOTE_A4, NOTE_G4, NOTE_E4, NOTE_C4 };
const int gameOverDurations[] = { 250, 50, 250, 50, 250, 50, 200, 200, 200, 250, 250, 500 };
const int gameOverLen = sizeof(gameOverMelody) / sizeof(gameOverMelody[0]);

// Control de audio no bloqueante
unsigned long noteStartTime = 0;
int noteIndex = 0;
bool isPlayingSFX = false;
unsigned long sfxEndTime = 0;

// --- ESTADOS DEL JUEGO ---
enum GameState {
  STATE_IDLE,
  STATE_PLAYING,
  STATE_PAUSED,
  STATE_GAME_OVER,
  STATE_WIN
};

GameState currentState = STATE_IDLE;

// --- VARIABLES DE JUEGO ---
int ballPos = 0;
int ballDir = 1; // 1: Hacia pared roja, -1: Hacia jugador (verde)
unsigned long lastMoveTime = 0;
int baseSpeed = 160;
int moveDelay = baseSpeed;
int minDelay = 25;

int score = 0;
int lives = 3;
const int maxLives = 3;
int level = 1;
const int maxScoreToWin = 15;

// Variables para Obstáculo Único
int obstaclePos = -1; // -1 significa que no hay obstáculo presente
bool isSmash = false;

// --- ANTIRREBOTE DE BOTONES ---
void updateButton(Button &btn) {
  bool currentReading = digitalRead(btn.pin);
  btn.pressedEvent = false;

  if (currentReading != btn.lastReading) {
    btn.lastDebounceTime = millis();
  }

  if ((millis() - btn.lastDebounceTime) > DEBOUNCE_DELAY) {
    if (currentReading != btn.stableState) {
      btn.stableState = currentReading;
      if (btn.stableState == LOW) {
        btn.pressedEvent = true;
      }
    }
  }
  btn.lastReading = currentReading;
}

// --- DIBUJAR ICONOS DE CORAZÓN EN OLED ---
void drawHearts(int count, int x, int y) {
  for (int i = 0; i < count; i++) {
    int px = x + i * 13;
    display.fillCircle(px + 2, y + 2, 2, SSD1306_WHITE);
    display.fillCircle(px + 6, y + 2, 2, SSD1306_WHITE);
    display.fillTriangle(px, y + 3, px + 8, y + 3, px + 4, y + 8, SSD1306_WHITE);
  }
}

// --- COLORES POR NIVEL PARA LA PELOTA ---
uint32_t getBallColor(int lvl) {
  switch (lvl) {
    case 1:  return strip.Color(0, 0, 255);     // Nivel 1: Azul
    case 2:  return strip.Color(0, 255, 255);   // Nivel 2: Cyan
    case 3:  return strip.Color(180, 0, 255);   // Nivel 3: Violeta
    default: return strip.Color(255, 140, 0);   // Nivel 4+: Amarillo / Fuego
  }
}

// --- EFECTOS VISUALES Y ANIMACIONES ---
void flashStrip(uint32_t color, int count, int ms) {
  for (int c = 0; c < count; c++) {
    strip.fill(color);
    strip.show();
    delay(ms);
    strip.clear();
    strip.show();
    delay(ms);
  }
}

void animRainbowChase() {
  for (long firstPixelHue = 0; firstPixelHue < 3 * 65536; firstPixelHue += 256) {
    for (int i = 0; i < strip.numPixels(); i++) {
      int pixelHue = firstPixelHue + (i * 65536L / strip.numPixels());
      strip.setPixelColor(i, strip.gamma32(strip.ColorHSV(pixelHue)));
    }
    strip.show();
    delay(10);
  }
}

// --- REPRODUCTOR DE MÚSICA NO BLOQUEANTE ---
void updateMusicEngine() {
  unsigned long now = millis();

  if (isPlayingSFX) {
    if (now >= sfxEndTime) {
      isPlayingSFX = false;
      noTone(PWM_PIN);
    }
    return;
  }

  if (currentState == STATE_IDLE) {
    int noteDuration = introDurations[noteIndex];
    if (now - noteStartTime >= (unsigned long)noteDuration) {
      noteStartTime = now;
      noteIndex = (noteIndex + 1) % introLen;
      int note = introMelody[noteIndex];
      if (note == REST) {
        noTone(PWM_PIN);
      } else {
        tone(PWM_PIN, note, noteDuration - 20);
      }
    }
  } 
  else if (currentState == STATE_PLAYING) {
    int speedFactor = max(40, 100 - (level * 5));
    int noteDuration = (gameDurations[noteIndex] * speedFactor) / 100;

    if (now - noteStartTime >= (unsigned long)noteDuration) {
      noteStartTime = now;
      noteIndex = (noteIndex + 1) % gameLen;
      int note = gameMelody[noteIndex];
      if (note == REST) {
        noTone(PWM_PIN);
      } else {
        tone(PWM_PIN, note, noteDuration - 15);
      }
    }
  } 
  else if (currentState == STATE_GAME_OVER) {
    int noteDuration = gameOverDurations[noteIndex];
    if (now - noteStartTime >= (unsigned long)noteDuration) {
      noteStartTime = now;
      noteIndex = (noteIndex + 1) % gameOverLen;
      int note = gameOverMelody[noteIndex];
      if (note == REST) {
        noTone(PWM_PIN);
      } else {
        tone(PWM_PIN, note, noteDuration - 20);
      }
    }
  } 
  else {
    noTone(PWM_PIN);
  }
}

// --- EFECTOS DE SONIDO (SFX) ---
void triggerSFX(int frequency, int durationMs) {
  isPlayingSFX = true;
  sfxEndTime = millis() + durationMs;
  if (frequency > 0) {
    tone(PWM_PIN, frequency, durationMs);
  } else {
    noTone(PWM_PIN);
  }
}

void playSoundHit() { triggerSFX(1400, 90); }
void playSoundSmash() { triggerSFX(2200, 180); }
void playSoundTrap() { triggerSFX(450, 120); }
void playSoundWallBounce() { triggerSFX(600, 40); }
void playSoundMiss() { triggerSFX(180, 300); }

void playSoundLevelUp() {
  isPlayingSFX = true;
  int notes[] = {NOTE_C5, NOTE_E5, NOTE_G5};
  for (int i = 0; i < 3; i++) {
    tone(PWM_PIN, notes[i], 70);
    delay(80);
  }
  noTone(PWM_PIN);
  isPlayingSFX = false;
}

void playSoundWin() {
  isPlayingSFX = true;
  int notes[] = {NOTE_C5, NOTE_E5, NOTE_G5, NOTE_C6};
  for (int i = 0; i < 4; i++) {
    tone(PWM_PIN, notes[i], 120);
    delay(130);
  }
  noTone(PWM_PIN);
  isPlayingSFX = false;
}

// --- GENERAR OBSTÁCULO (A partir del nivel 3) ---
void spawnObstacleForLevel(int lvl) {
  if (lvl >= 3) {
    // Genera el obstáculo manteniendo una distancia segura del jugador (LEDs 0-5)
    obstaclePos = random(6, NUM_LEDS - 4);
  } else {
    obstaclePos = -1; // En nivel 1 y 2 no hay obstáculos
  }
}

// --- PANTALLA OLED ---
void updateDisplay() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  switch (currentState) {
    case STATE_IDLE:
      display.setTextSize(2);
      display.setCursor(18, 5);
      display.println("LED PONG");
      
      display.setTextSize(1);
      display.setCursor(10, 32);
      display.println("SW1: Iniciar");
      display.setCursor(10, 48);
      display.println("SW2: Golpear");
      break;

    case STATE_PLAYING:
      display.setTextSize(1);
      display.setCursor(0, 0);
      display.print("NV:"); display.print(level);
      display.setCursor(45, 0);
      display.print("PTS:"); display.print(score);
      
      if (isSmash) {
        display.setCursor(92, 0);
        display.print("SMASH!");
      }
      
      display.drawFastHLine(0, 10, 128, SSD1306_WHITE);
      
      display.setTextSize(1);
      display.setCursor(10, 20);
      display.print("Vidas: ");
      drawHearts(lives, 55, 18);

      display.setCursor(15, 45);
      display.print("Velocidad: "); display.print(baseSpeed - moveDelay + 10);
      break;

    case STATE_PAUSED:
      display.setTextSize(2);
      display.setCursor(28, 18);
      display.println("PAUSA");
      display.setTextSize(1);
      display.setCursor(15, 45);
      display.println("SW1: Reanudar");
      break;

    case STATE_GAME_OVER:
      display.setTextSize(2);
      display.setCursor(10, 8);
      display.println("GAME OVER");
      
      display.setTextSize(1);
      display.setCursor(20, 34);
      display.print("Puntaje Final: "); display.print(score);
      
      display.setCursor(15, 50);
      display.println("SW1: Reiniciar");
      break;

    case STATE_WIN:
      display.setTextSize(2);
      display.setCursor(5, 8);
      display.println("¡VICTORIA!");
      
      display.setTextSize(1);
      display.setCursor(20, 34);
      display.print("Puntaje Final: "); display.print(score);
      
      display.setCursor(15, 50);
      display.println("SW1: Reiniciar");
      break;
  }
  display.display();
}

// --- ACTUALIZACIÓN DE TIRA LED ---
void updateLEDs() {
  strip.clear();

  // 1. Extremo inicial: Verde (Zona Jugador)
  strip.setPixelColor(0, strip.Color(0, 255, 0));

  // 2. Extremo opuesto: Rojo (Pared Automática)
  strip.setPixelColor(NUM_LEDS - 1, strip.Color(255, 0, 0));

  if (currentState == STATE_PLAYING || currentState == STATE_PAUSED) {
    // 3. Dibujar obstáculo activo (Amarillo)
    if (obstaclePos > 1 && obstaclePos < NUM_LEDS - 1) {
      strip.setPixelColor(obstaclePos, strip.Color(255, 255, 0));
    }

    // 4. Pelota principal y Estela
    uint32_t ballColor = getBallColor(level);
    uint8_t r = (uint8_t)(ballColor >> 16);
    uint8_t g = (uint8_t)(ballColor >> 8);
    uint8_t b = (uint8_t)ballColor;

    if (ballPos >= 0 && ballPos < NUM_LEDS) {
      strip.setPixelColor(ballPos, ballColor);
    }

    // Estela 1
    int tail1 = ballPos - ballDir;
    if (tail1 > 0 && tail1 < NUM_LEDS - 1 && tail1 != obstaclePos) {
      strip.setPixelColor(tail1, strip.Color(r / 2, g / 2, b / 2));
    }

    // Estela 2
    int tail2 = ballPos - (2 * ballDir);
    if (tail2 > 0 && tail2 < NUM_LEDS - 1 && tail2 != obstaclePos) {
      strip.setPixelColor(tail2, strip.Color(r / 5, g / 5, b / 5));
    }
  }

  strip.show();
}

// --- GESTIÓN DE PÉRDIDA DE VIDA ---
void handleMiss() {
  lives--;
  flashStrip(strip.Color(255, 0, 0), 2, 70);
  playSoundMiss();

  if (lives <= 0) {
    currentState = STATE_GAME_OVER;
    noteIndex = 0;
    noteStartTime = millis();
    updateLEDs();
    updateDisplay();
  } else {
    ballPos = 0;
    ballDir = 1;
    isSmash = false;
    spawnObstacleForLevel(level);
    lastMoveTime = millis();
    updateLEDs();
    updateDisplay();
  }
}

// --- EVALUACIÓN DE CAMBIO DE NIVEL ---
void checkLevelChange(int newLevel) {
  if (newLevel > level) {
    level = newLevel;
    playSoundLevelUp();
    spawnObstacleForLevel(level);
  } else {
    level = newLevel;
  }
}

void resetGame() {
  score = 0;
  level = 1;
  lives = maxLives;
  moveDelay = baseSpeed;
  ballPos = 0;
  ballDir = 1;
  isSmash = false;
  obstaclePos = -1;
  noteIndex = 0;
  noteStartTime = millis();
  currentState = STATE_PLAYING;
  updateDisplay();
}

void setup() {
  pinMode(btnSW1.pin, INPUT_PULLUP);
  pinMode(btnSW2.pin, INPUT_PULLUP);
  pinMode(PWM_PIN, OUTPUT);

  randomSeed(analogRead(0));

  Wire.begin(I2C_SDA, I2C_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    for (;;);
  }

  strip.begin();
  strip.setBrightness(50);
  strip.show();

  noteStartTime = millis();
  updateDisplay();
}

void loop() {
  // 1. Antirrebote de botones
  updateButton(btnSW1);
  updateButton(btnSW2);

  // 2. Música no bloqueante
  updateMusicEngine();

  // 3. Control SW1 (Inicio / Pausa / Reinicio)
  if (btnSW1.pressedEvent) {
    if (currentState == STATE_IDLE || currentState == STATE_GAME_OVER || currentState == STATE_WIN) {
      resetGame();
    } else if (currentState == STATE_PLAYING) {
      currentState = STATE_PAUSED;
      noTone(PWM_PIN);
      updateDisplay();
    } else if (currentState == STATE_PAUSED) {
      currentState = STATE_PLAYING;
      noteStartTime = millis();
      updateDisplay();
    }
  }

  // 4. Lógica del juego
  if (currentState == STATE_IDLE) {
    updateLEDs();
  } 
  else if (currentState == STATE_PLAYING) {
    // Pulsación de SW2 (Acción del jugador)
    if (btnSW2.pressedEvent) {
      // GOLPE PERFECTO (SMASH): Pelota en LED 0
      if (ballPos == 0 && ballDir == -1) {
        score += 2;
        isSmash = true;
        ballDir = 1;
        
        int nextLevel = (score / 3) + 1;
        moveDelay = max(minDelay, (baseSpeed - (score * 6)) / 2);

        flashStrip(strip.Color(0, 255, 0), 2, 40);
        playSoundSmash();
        checkLevelChange(nextLevel);

        if (score >= maxScoreToWin) {
          currentState = STATE_WIN;
          updateDisplay();
          animRainbowChase();
          playSoundWin();
        } else {
          updateDisplay();
        }
      }
      // GOLPE NORMAL: Pelota en LED 1
      else if (ballPos == 1 && ballDir == -1) {
        score++;
        isSmash = false;
        ballDir = 1;
        
        int nextLevel = (score / 3) + 1;
        moveDelay = max(minDelay, baseSpeed - (score * 6));

        flashStrip(strip.Color(0, 255, 0), 1, 50);
        playSoundHit();
        checkLevelChange(nextLevel);

        if (score >= maxScoreToWin) {
          currentState = STATE_WIN;
          updateDisplay();
          animRainbowChase();
          playSoundWin();
        } else {
          updateDisplay();
        }
      } 
      // Presión fuera de tiempo
      else if (ballPos > 1) {
        handleMiss();
      }
    }

    // Movimiento temporalizado de la pelota
    if (millis() - lastMoveTime >= (unsigned long)moveDelay) {
      lastMoveTime = millis();
      ballPos += ballDir;

      // COLISIÓN CON EL OBSTÁCULO
      if (obstaclePos != -1 && ballPos == obstaclePos) {
        playSoundTrap();
        
        if (random(0, 2) == 0) {
          ballDir *= -1;
        } else {
          moveDelay = max(minDelay, moveDelay / 2);
        }

        obstaclePos = -1;
      }

      // Rebote automático en pared roja
      if (ballPos >= NUM_LEDS - 1) {
        ballPos = NUM_LEDS - 1;
        ballDir = -1;
        isSmash = false;
        playSoundWallBounce();
      } 
      // Fallo en LED verde
      else if (ballPos < 0) {
        handleMiss();
      }

      updateLEDs();
    }
  }
}
/*#include <Wire.h> // v2
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_NeoPixel.h>

// --- CONFIGURACIÓN DE PINES Y PANTALLA ---
#define I2C_SDA 8
#define I2C_SCL 9
#define sw1_PIN 10      // Inicio / Pausa / Reinicio
#define sw2_PIN 11      // Botón de Acción (Golpear pelota)
#define PWM_PIN 12      // Pin del Buzzer Pasivo
#define LED_PIN 13      // Pin de datos WS2812B
#define NUM_LEDS 24     // Cantidad de LEDs

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// --- ESTRUCTURA PARA ANTIRREBOTE Y DETECCIÓN DE FLANCO ---
struct Button {
  uint8_t pin;
  bool lastReading;
  bool stableState;
  bool pressedEvent;
  unsigned long lastDebounceTime;
};

Button btnSW1 = {sw1_PIN, HIGH, HIGH, false, 0};
Button btnSW2 = {sw2_PIN, HIGH, HIGH, false, 0};

const unsigned long DEBOUNCE_DELAY = 35; // ms

// --- NOTAS MUSICALES ---
#define NOTE_C4  262
#define NOTE_D4  294
#define NOTE_E4  330
#define NOTE_F4  349
#define NOTE_G4  392
#define NOTE_A4  440
#define NOTE_B4  494
#define NOTE_C5  523
#define NOTE_D5  587
#define NOTE_E5  659
#define NOTE_F5  698
#define NOTE_G5  784
#define NOTE_A5  880
#define NOTE_C6  1047
#define REST     0

// Melodías
const int introMelody[] = { NOTE_C4, NOTE_E4, NOTE_G4, NOTE_C5, NOTE_G4, NOTE_E4, NOTE_D4, NOTE_F4, NOTE_A4, NOTE_D5, NOTE_A4, NOTE_F4 };
const int introDurations[] = { 150, 150, 150, 300, 150, 150, 150, 150, 150, 300, 150, 150 };
const int introLen = sizeof(introMelody) / sizeof(introMelody[0]);

const int gameMelody[] = { NOTE_E5, REST, NOTE_E5, REST, NOTE_C5, NOTE_E5, NOTE_G5, REST, NOTE_G4, REST };
const int gameDurations[] = { 100, 50, 100, 50, 100, 100, 150, 50, 150, 100 };
const int gameLen = sizeof(gameMelody) / sizeof(gameMelody[0]);

// Control de audio no bloqueante
unsigned long noteStartTime = 0;
int noteIndex = 0;
bool isPlayingSFX = false;
unsigned long sfxEndTime = 0;

// --- ESTADOS DEL JUEGO ---
enum GameState {
  STATE_IDLE,
  STATE_PLAYING,
  STATE_PAUSED,
  STATE_GAME_OVER,
  STATE_WIN
};

GameState currentState = STATE_IDLE;

// --- VARIABLES DE JUEGO ---
int ballPos = 0;
int ballDir = 1; // 1: Hacia pared roja, -1: Hacia jugador (verde)
unsigned long lastMoveTime = 0;
int baseSpeed = 160;
int moveDelay = baseSpeed;
int minDelay = 25;

int score = 0;
int lives = 3;
const int maxLives = 3;
int level = 1;
const int maxScoreToWin = 15;

// Variables para Obstáculo Único
int obstaclePos = -1; // -1 significa que no hay obstáculo presente
bool isSmash = false;

// --- ANTIRREBOTE DE BOTONES ---
void updateButton(Button &btn) {
  bool currentReading = digitalRead(btn.pin);
  btn.pressedEvent = false;

  if (currentReading != btn.lastReading) {
    btn.lastDebounceTime = millis();
  }

  if ((millis() - btn.lastDebounceTime) > DEBOUNCE_DELAY) {
    if (currentReading != btn.stableState) {
      btn.stableState = currentReading;
      if (btn.stableState == LOW) {
        btn.pressedEvent = true;
      }
    }
  }
  btn.lastReading = currentReading;
}

// --- DIBUJAR ICONOS DE CORAZÓN EN OLED ---
void drawHearts(int count, int x, int y) {
  for (int i = 0; i < count; i++) {
    int px = x + i * 13;
    display.fillCircle(px + 2, y + 2, 2, SSD1306_WHITE);
    display.fillCircle(px + 6, y + 2, 2, SSD1306_WHITE);
    display.fillTriangle(px, y + 3, px + 8, y + 3, px + 4, y + 8, SSD1306_WHITE);
  }
}

// --- COLORES POR NIVEL PARA LA PELOTA ---
uint32_t getBallColor(int lvl) {
  switch (lvl) {
    case 1:  return strip.Color(0, 0, 255);     // Nivel 1: Azul
    case 2:  return strip.Color(0, 255, 255);   // Nivel 2: Cyan
    case 3:  return strip.Color(180, 0, 255);   // Nivel 3: Violeta
    default: return strip.Color(255, 140, 0);   // Nivel 4+: Amarillo / Fuego
  }
}

// --- EFECTOS VISUALES Y ANIMACIONES ---
void flashStrip(uint32_t color, int count, int ms) {
  for (int c = 0; c < count; c++) {
    strip.fill(color);
    strip.show();
    delay(ms);
    strip.clear();
    strip.show();
    delay(ms);
  }
}

void animRainbowChase() {
  for (long firstPixelHue = 0; firstPixelHue < 3 * 65536; firstPixelHue += 256) {
    for (int i = 0; i < strip.numPixels(); i++) {
      int pixelHue = firstPixelHue + (i * 65536L / strip.numPixels());
      strip.setPixelColor(i, strip.gamma32(strip.ColorHSV(pixelHue)));
    }
    strip.show();
    delay(10);
  }
}

// --- REPRODUCTOR DE MÚSICA NO BLOQUEANTE ---
void updateMusicEngine() {
  unsigned long now = millis();

  if (isPlayingSFX) {
    if (now >= sfxEndTime) {
      isPlayingSFX = false;
      noTone(PWM_PIN);
    }
    return;
  }

  if (currentState == STATE_IDLE) {
    int noteDuration = introDurations[noteIndex];
    if (now - noteStartTime >= (unsigned long)noteDuration) {
      noteStartTime = now;
      noteIndex = (noteIndex + 1) % introLen;
      int note = introMelody[noteIndex];
      if (note == REST) {
        noTone(PWM_PIN);
      } else {
        tone(PWM_PIN, note, noteDuration - 20);
      }
    }
  } 
  else if (currentState == STATE_PLAYING) {
    int speedFactor = max(40, 100 - (level * 5));
    int noteDuration = (gameDurations[noteIndex] * speedFactor) / 100;

    if (now - noteStartTime >= (unsigned long)noteDuration) {
      noteStartTime = now;
      noteIndex = (noteIndex + 1) % gameLen;
      int note = gameMelody[noteIndex];
      if (note == REST) {
        noTone(PWM_PIN);
      } else {
        tone(PWM_PIN, note, noteDuration - 15);
      }
    }
  } 
  else {
    noTone(PWM_PIN);
  }
}

// --- EFECTOS DE SONIDO (SFX) ---
void triggerSFX(int frequency, int durationMs) {
  isPlayingSFX = true;
  sfxEndTime = millis() + durationMs;
  if (frequency > 0) {
    tone(PWM_PIN, frequency, durationMs);
  } else {
    noTone(PWM_PIN);
  }
}

void playSoundHit() { triggerSFX(1400, 90); }
void playSoundSmash() { triggerSFX(2200, 180); }
void playSoundTrap() { triggerSFX(450, 120); } // Sonido al activar el obstáculo
void playSoundWallBounce() { triggerSFX(600, 40); }
void playSoundMiss() { triggerSFX(180, 300); }

// Sonido al subir de nivel (Arpeggio ascendente rápido)
void playSoundLevelUp() {
  isPlayingSFX = true;
  int notes[] = {NOTE_C5, NOTE_E5, NOTE_G5};
  for (int i = 0; i < 3; i++) {
    tone(PWM_PIN, notes[i], 70);
    delay(80);
  }
  noTone(PWM_PIN);
  isPlayingSFX = false;
}

void playSoundWin() {
  isPlayingSFX = true;
  int notes[] = {NOTE_C5, NOTE_E5, NOTE_G5, NOTE_C6};
  for (int i = 0; i < 4; i++) {
    tone(PWM_PIN, notes[i], 120);
    delay(130);
  }
  noTone(PWM_PIN);
  isPlayingSFX = false;
}

void playSoundGameOver() {
  isPlayingSFX = true;
  int notes[] = {NOTE_A4, NOTE_F4, NOTE_D4, NOTE_C4};
  for (int i = 0; i < 4; i++) {
    tone(PWM_PIN, notes[i], 150);
    delay(160);
  }
  noTone(PWM_PIN);
  isPlayingSFX = false;
}

// --- GENERAR OBSTÁCULO (A partir del nivel 3) ---
void spawnObstacleForLevel(int lvl) {
  if (lvl >= 3) {
    // Posiciona 1 obstáculo en el centro (entre LED 3 y NUM_LEDS-4)
    obstaclePos = random(3, NUM_LEDS - 3);
  } else {
    obstaclePos = -1; // En nivel 1 y 2 no hay obstáculos
  }
}

// --- PANTALLA OLED ---
void updateDisplay() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  switch (currentState) {
    case STATE_IDLE:
      display.setTextSize(2);
      display.setCursor(18, 5);
      display.println("LED PONG");
      
      display.setTextSize(1);
      display.setCursor(10, 32);
      display.println("SW1: Iniciar");
      display.setCursor(10, 48);
      display.println("SW2: Golpear");
      break;

    case STATE_PLAYING:
      display.setTextSize(1);
      display.setCursor(0, 0);
      display.print("NV:"); display.print(level);
      display.setCursor(45, 0);
      display.print("PTS:"); display.print(score);
      
      if (isSmash) {
        display.setCursor(92, 0);
        display.print("SMASH!");
      }
      
      display.drawFastHLine(0, 10, 128, SSD1306_WHITE);
      
      display.setTextSize(1);
      display.setCursor(10, 20);
      display.print("Vidas: ");
      drawHearts(lives, 55, 18);

      display.setCursor(15, 45);
      display.print("Velocidad: "); display.print(baseSpeed - moveDelay + 10);
      break;

    case STATE_PAUSED:
      display.setTextSize(2);
      display.setCursor(28, 18);
      display.println("PAUSA");
      display.setTextSize(1);
      display.setCursor(15, 45);
      display.println("SW1: Reanudar");
      break;

    case STATE_GAME_OVER:
      display.setTextSize(2);
      display.setCursor(10, 8);
      display.println("GAME OVER");
      
      display.setTextSize(1);
      display.setCursor(20, 34);
      display.print("Puntaje Final: "); display.print(score);
      
      display.setCursor(15, 50);
      display.println("SW1: Reiniciar");
      break;

    case STATE_WIN:
      display.setTextSize(2);
      display.setCursor(5, 8);
      display.println("¡VICTORIA!");
      
      display.setTextSize(1);
      display.setCursor(20, 34);
      display.print("Puntaje Final: "); display.print(score);
      
      display.setCursor(15, 50);
      display.println("SW1: Reiniciar");
      break;
  }
  display.display();
}

// --- ACTUALIZACIÓN DE TIRA LED (ESTELA Y OBSTÁCULO) ---
void updateLEDs() {
  strip.clear();

  // 1. Extremo inicial: Verde (Zona Jugador)
  strip.setPixelColor(0, strip.Color(0, 255, 0));

  // 2. Extremo opuesto: Rojo (Pared Automática)
  strip.setPixelColor(NUM_LEDS - 1, strip.Color(255, 0, 0));

  if (currentState == STATE_PLAYING || currentState == STATE_PAUSED) {
    // 3. Dibujar obstáculo activo (Amarillo)
    if (obstaclePos > 1 && obstaclePos < NUM_LEDS - 1) {
      strip.setPixelColor(obstaclePos, strip.Color(255, 255, 0));
    }

    // 4. Pelota principal y Estela
    uint32_t ballColor = getBallColor(level);
    uint8_t r = (uint8_t)(ballColor >> 16);
    uint8_t g = (uint8_t)(ballColor >> 8);
    uint8_t b = (uint8_t)ballColor;

    if (ballPos >= 0 && ballPos < NUM_LEDS) {
      strip.setPixelColor(ballPos, ballColor);
    }

    // Estela 1 (50% brillo)
    int tail1 = ballPos - ballDir;
    if (tail1 > 0 && tail1 < NUM_LEDS - 1 && tail1 != obstaclePos) {
      strip.setPixelColor(tail1, strip.Color(r / 2, g / 2, b / 2));
    }

    // Estela 2 (20% brillo)
    int tail2 = ballPos - (2 * ballDir);
    if (tail2 > 0 && tail2 < NUM_LEDS - 1 && tail2 != obstaclePos) {
      strip.setPixelColor(tail2, strip.Color(r / 5, g / 5, b / 5));
    }
  }

  strip.show();
}

// --- GESTIÓN DE PÉRDIDA DE VIDA ---
void handleMiss() {
  lives--;
  flashStrip(strip.Color(255, 0, 0), 2, 70); // Parpadeo rojo en la tira
  playSoundMiss();

  if (lives <= 0) {
    currentState = STATE_GAME_OVER;
    updateLEDs();
    updateDisplay();
    playSoundGameOver();
  } else {
    ballPos = 0;
    ballDir = 1;
    isSmash = false;
    spawnObstacleForLevel(level); // Regenerar obstáculo si aplica para la nueva ronda
    lastMoveTime = millis();
    updateLEDs();
    updateDisplay();
  }
}

// --- EVALUACIÓN DE CAMBIO DE NIVEL Y REGISTRO ---
void checkLevelChange(int newLevel) {
  if (newLevel > level) {
    level = newLevel;
    playSoundLevelUp();          // Reproducir tono al subir de nivel
    spawnObstacleForLevel(level); // Generar obstáculo según el nuevo nivel
  } else {
    level = newLevel;
  }
}

void resetGame() {
  score = 0;
  level = 1;
  lives = maxLives;
  moveDelay = baseSpeed;
  ballPos = 0;
  ballDir = 1;
  isSmash = false;
  obstaclePos = -1; // En nivel 1 no hay obstáculo
  noteIndex = 0;
  noteStartTime = millis();
  currentState = STATE_PLAYING;
  updateDisplay();
}

void setup() {
  pinMode(btnSW1.pin, INPUT_PULLUP);
  pinMode(btnSW2.pin, INPUT_PULLUP);
  pinMode(PWM_PIN, OUTPUT);

  randomSeed(analogRead(0));

  Wire.begin(I2C_SDA, I2C_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    for (;;);
  }

  strip.begin();
  strip.setBrightness(50);
  strip.show();

  noteStartTime = millis();
  updateDisplay();
}

void loop() {
  // 1. Antirrebote de botones
  updateButton(btnSW1);
  updateButton(btnSW2);

  // 2. Música no bloqueante
  updateMusicEngine();

  // 3. Control SW1 (Inicio / Pausa / Reinicio)
  if (btnSW1.pressedEvent) {
    if (currentState == STATE_IDLE || currentState == STATE_GAME_OVER || currentState == STATE_WIN) {
      resetGame();
    } else if (currentState == STATE_PLAYING) {
      currentState = STATE_PAUSED;
      noTone(PWM_PIN);
      updateDisplay();
    } else if (currentState == STATE_PAUSED) {
      currentState = STATE_PLAYING;
      noteStartTime = millis();
      updateDisplay();
    }
  }

  // 4. Lógica del juego
  if (currentState == STATE_IDLE) {
    updateLEDs();
  } 
  else if (currentState == STATE_PLAYING) {
    // Pulsación de SW2 (Acción del jugador)
    if (btnSW2.pressedEvent) {
      // GOLPE PERFECTO (SMASH): Pelota en LED 0 exacto
      if (ballPos == 0 && ballDir == -1) {
        score += 2;
        isSmash = true;
        ballDir = 1;
        
        int nextLevel = (score / 3) + 1;
        moveDelay = max(minDelay, (baseSpeed - (score * 6)) / 2);

        flashStrip(strip.Color(0, 255, 0), 2, 40);
        playSoundSmash();
        checkLevelChange(nextLevel);

        if (score >= maxScoreToWin) {
          currentState = STATE_WIN;
          updateDisplay();
          animRainbowChase();
          playSoundWin();
        } else {
          updateDisplay();
        }
      }
      // GOLPE NORMAL: Pelota en LED 1
      else if (ballPos == 1 && ballDir == -1) {
        score++;
        isSmash = false;
        ballDir = 1;
        
        int nextLevel = (score / 3) + 1;
        moveDelay = max(minDelay, baseSpeed - (score * 6));

        flashStrip(strip.Color(0, 255, 0), 1, 50);
        playSoundHit();
        checkLevelChange(nextLevel);

        if (score >= maxScoreToWin) {
          currentState = STATE_WIN;
          updateDisplay();
          animRainbowChase();
          playSoundWin();
        } else {
          updateDisplay();
        }
      } 
      // Presión fuera de tiempo = Pierde vida
      else if (ballPos > 1) {
        handleMiss();
      }
    }

    // Movimiento temporalizado de la pelota
    if (millis() - lastMoveTime >= (unsigned long)moveDelay) {
      lastMoveTime = millis();
      ballPos += ballDir;

      // COLISIÓN CON EL OBSTÁCULO AMARILLO (Único y de 1 solo uso)
      if (obstaclePos != -1 && ballPos == obstaclePos) {
        playSoundTrap(); // 1. Reproducir sonido del obstáculo
        
        // 2. Aplicar efecto (Inversión de trayectoria o impulso de velocidad)
        if (random(0, 2) == 0) {
          ballDir *= -1;
        } else {
          moveDelay = max(minDelay, moveDelay / 2);
        }

        // 3. Eliminar el obstáculo consumido de la tira
        obstaclePos = -1;
      }

      // Rebote automático en la pared roja
      if (ballPos >= NUM_LEDS - 1) {
        ballPos = NUM_LEDS - 1;
        ballDir = -1;
        isSmash = false;
        playSoundWallBounce();
      } 
      // Se pasa del LED verde sin ser devuelta = Pierde vida
      else if (ballPos < 0) {
        handleMiss();
      }

      updateLEDs();
    }
  }
}*/
/*#include <Wire.h> // v1
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_NeoPixel.h>

// --- CONFIGURACIÓN DE PINES Y PANTALLA ---
#define I2C_SDA 8
#define I2C_SCL 9
#define sw1_PIN 10      // Inicio / Pausa / Reinicio
#define sw2_PIN 11      // Botón de Acción (Golpear pelota)
#define PWM_PIN 12      // Pin del Buzzer Pasivo
#define LED_PIN 13      // Pin de datos WS2812B
#define NUM_LEDS 22     // Cantidad de LEDs

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// --- ESTRUCTURA PARA ANTIRREBOTE Y DETECCIÓN DE FLANCO ---
struct Button {
  uint8_t pin;
  bool lastReading;
  bool stableState;
  bool pressedEvent;
  unsigned long lastDebounceTime;
};

Button btnSW1 = {sw1_PIN, HIGH, HIGH, false, 0};
Button btnSW2 = {sw2_PIN, HIGH, HIGH, false, 0};

const unsigned long DEBOUNCE_DELAY = 35; // ms para estabilizar lectura

// --- NOTAS MUSICALES ---
#define NOTE_C4  262
#define NOTE_D4  294
#define NOTE_E4  330
#define NOTE_F4  349
#define NOTE_G4  392
#define NOTE_A4  440
#define NOTE_B4  494
#define NOTE_C5  523
#define NOTE_D5  587
#define NOTE_E5  659
#define NOTE_F5  698
#define NOTE_G5  784
#define NOTE_A5  880
#define NOTE_C6  1047
#define REST     0

// Melodía de Menú / Inicio
const int introMelody[] = {
  NOTE_C4, NOTE_E4, NOTE_G4, NOTE_C5, NOTE_G4, NOTE_E4,
  NOTE_D4, NOTE_F4, NOTE_A4, NOTE_D5, NOTE_A4, NOTE_F4
};
const int introDurations[] = { 150, 150, 150, 300, 150, 150, 150, 150, 150, 300, 150, 150 };
const int introLen = sizeof(introMelody) / sizeof(introMelody[0]);

// Melodía durante la Partida
const int gameMelody[] = {
  NOTE_E5, REST, NOTE_E5, REST, NOTE_C5, NOTE_E5, NOTE_G5, REST, NOTE_G4, REST
};
const int gameDurations[] = { 100, 50, 100, 50, 100, 100, 150, 50, 150, 100 };
const int gameLen = sizeof(gameMelody) / sizeof(gameMelody[0]);

// Control de audio no bloqueante
unsigned long noteStartTime = 0;
int noteIndex = 0;
bool isPlayingSFX = false;
unsigned long sfxEndTime = 0;

// --- ESTADOS DEL JUEGO ---
enum GameState {
  STATE_IDLE,
  STATE_PLAYING,
  STATE_PAUSED,
  STATE_GAME_OVER,
  STATE_WIN
};

GameState currentState = STATE_IDLE;

// --- VARIABLES DE JUEGO ---
int ballPos = 0;
int ballDir = 1; // 1: Hacia pared roja, -1: Hacia jugador (verde)
unsigned long lastMoveTime = 0;
int baseSpeed = 100; // Velocidad inicial (en ms por paso). Mayor número = Más lento.
int moveDelay = baseSpeed;
int minDelay = 20; // Límite de velocidad máxima (en ms). Menor número = Más rápido.

int score = 0;
int level = 1;
const int maxScoreToWin = 15;

// --- SISTEMA DE ANTIRREBOTE ---
void updateButton(Button &btn) {
  bool currentReading = digitalRead(btn.pin);
  btn.pressedEvent = false;

  if (currentReading != btn.lastReading) {
    btn.lastDebounceTime = millis();
  }

  if ((millis() - btn.lastDebounceTime) > DEBOUNCE_DELAY) {
    if (currentReading != btn.stableState) {
      btn.stableState = currentReading;
      if (btn.stableState == LOW) {
        btn.pressedEvent = true;
      }
    }
  }

  btn.lastReading = currentReading;
}

// --- REPRODUCTOR DE MÚSICA NO BLOQUEANTE ---
void updateMusicEngine() {
  unsigned long now = millis();

  if (isPlayingSFX) {
    if (now >= sfxEndTime) {
      isPlayingSFX = false;
      noTone(PWM_PIN);
    }
    return;
  }

  if (currentState == STATE_IDLE) {
    int noteDuration = introDurations[noteIndex];
    if (now - noteStartTime >= (unsigned long)noteDuration) {
      noteStartTime = now;
      noteIndex = (noteIndex + 1) % introLen;
      int note = introMelody[noteIndex];
      if (note == REST) {
        noTone(PWM_PIN);
      } else {
        tone(PWM_PIN, note, noteDuration - 20);
      }
    }
  } 
  else if (currentState == STATE_PLAYING) {
    int speedFactor = max(40, 100 - (level * 5));
    int noteDuration = (gameDurations[noteIndex] * speedFactor) / 100;

    if (now - noteStartTime >= (unsigned long)noteDuration) {
      noteStartTime = now;
      noteIndex = (noteIndex + 1) % gameLen;
      int note = gameMelody[noteIndex];
      if (note == REST) {
        noTone(PWM_PIN);
      } else {
        tone(PWM_PIN, note, noteDuration - 15);
      }
    }
  } 
  else {
    noTone(PWM_PIN);
  }
}

// --- EFECTOS DE SONIDO (SFX) ---
void triggerSFX(int frequency, int durationMs) {
  isPlayingSFX = true;
  sfxEndTime = millis() + durationMs;
  if (frequency > 0) {
    tone(PWM_PIN, frequency, durationMs);
  } else {
    noTone(PWM_PIN);
  }
}

void playSoundHit() {
  triggerSFX(1400, 90);
}

void playSoundWallBounce() {
  triggerSFX(600, 40);
}

void playSoundMiss() {
  triggerSFX(180, 350);
}

void playSoundWin() {
  isPlayingSFX = true;
  int notes[] = {NOTE_C5, NOTE_E5, NOTE_G5, NOTE_C6};
  for (int i = 0; i < 4; i++) {
    tone(PWM_PIN, notes[i], 120);
    delay(130);
  }
  noTone(PWM_PIN);
  isPlayingSFX = false;
}

void playSoundGameOver() {
  isPlayingSFX = true;
  int notes[] = {NOTE_A4, NOTE_F4, NOTE_D4, NOTE_C4};
  for (int i = 0; i < 4; i++) {
    tone(PWM_PIN, notes[i], 150);
    delay(160);
  }
  noTone(PWM_PIN);
  isPlayingSFX = false;
}

// --- PANTALLA OLED ---
void updateDisplay() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  switch (currentState) {
    case STATE_IDLE:
      display.setTextSize(2);
      display.setCursor(18, 5);
      display.println("LED PONG");
      display.setTextSize(1);
      display.setCursor(10, 32);
      display.println("SW1: Iniciar");
      display.setCursor(10, 48);
      display.println("SW2: Golpear");
      break;

    case STATE_PLAYING:
      display.setTextSize(1);
      display.setCursor(0, 0);
      display.print("NIVEL: "); display.print(level);
      display.setCursor(75, 0);
      display.print("PTS: "); display.print(score);
      
      display.drawFastHLine(0, 12, 128, SSD1306_WHITE);
      
      display.setTextSize(1);
      display.setCursor(22, 28);
      display.println("¡Asciende!");
      display.setCursor(15, 46);
      display.print("Velocidad: "); display.print(baseSpeed - moveDelay + 10);
      break;

    case STATE_PAUSED:
      display.setTextSize(2);
      display.setCursor(28, 18);
      display.println("PAUSA");
      display.setTextSize(1);
      display.setCursor(15, 45);
      display.println("SW1: Reanudar");
      break;

    case STATE_GAME_OVER:
      display.setTextSize(2);
      display.setCursor(10, 8);
      display.println("GAME OVER");
      display.setTextSize(1);
      display.setCursor(20, 34);
      display.print("Puntaje Final: "); display.print(score);
      display.setCursor(15, 50);
      display.println("SW1: Reiniciar");
      break;

    case STATE_WIN:
      display.setTextSize(2);
      display.setCursor(5, 8);
      display.println("¡VICTORIA!");
      display.setTextSize(1);
      display.setCursor(20, 34);
      display.print("Puntaje Final: "); display.print(score);
      display.setCursor(15, 50);
      display.println("SW1: Reiniciar");
      break;
  }
  display.display();
}

// --- ACTUALIZACIÓN DE TIRA LED ---
void updateLEDs() {
  strip.clear();

  // Extremo inicial: Verde (Zona del Jugador)
  strip.setPixelColor(0, strip.Color(0, 255, 0));

  // Extremo opuesto: Rojo (Pared Automática)
  strip.setPixelColor(NUM_LEDS - 1, strip.Color(255, 0, 0));

  // Pelota: Azul
  if (currentState == STATE_PLAYING || currentState == STATE_PAUSED) {
    if (ballPos >= 0 && ballPos < NUM_LEDS) {
      strip.setPixelColor(ballPos, strip.Color(0, 0, 255));
    }
  }

  strip.show();
}

void resetGame() {
  score = 0;
  level = 1;
  moveDelay = baseSpeed;
  ballPos = 0;
  ballDir = 1; // Comienza viajando hacia la pared roja
  noteIndex = 0;
  noteStartTime = millis();
  currentState = STATE_PLAYING;
  updateDisplay();
}

void setup() {
  pinMode(btnSW1.pin, INPUT_PULLUP);
  pinMode(btnSW2.pin, INPUT_PULLUP);
  pinMode(PWM_PIN, OUTPUT);

  Wire.begin(I2C_SDA, I2C_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    for (;;);
  }

  strip.begin();
  strip.setBrightness(50);
  strip.show();

  noteStartTime = millis();
  updateDisplay();
}

void loop() {
  // 1. Actualizar estado filtrado de botones
  updateButton(btnSW1);
  updateButton(btnSW2);

  // 2. Controlador de música de fondo
  updateMusicEngine();

  // 3. Control SW1 (Inicio / Pausa / Reinicio)
  if (btnSW1.pressedEvent) {
    if (currentState == STATE_IDLE || currentState == STATE_GAME_OVER || currentState == STATE_WIN) {
      resetGame();
    } else if (currentState == STATE_PLAYING) {
      currentState = STATE_PAUSED;
      noTone(PWM_PIN);
      updateDisplay();
    } else if (currentState == STATE_PAUSED) {
      currentState = STATE_PLAYING;
      noteStartTime = millis();
      updateDisplay();
    }
  }

  // 4. Lógica principal durante la partida
  if (currentState == STATE_IDLE) {
    updateLEDs();
  } 
  else if (currentState == STATE_PLAYING) {
    // Pulsación de SW2: Acción del jugador al llegar la pelota al extremo VERDE
    if (btnSW2.pressedEvent) {
      // Golpe certero: la pelota está regresando (ballDir == -1) y está en la zona verde (pos <= 1)
      if (ballPos <= 1 && ballDir == -1) {
        playSoundHit();
        score++;
        ballDir = 1; // Redirigir hacia la pared roja

        if (score % 3 == 0) {
          level++;
        }
        moveDelay = max(minDelay, baseSpeed - (score * 6));

        if (score >= maxScoreToWin) {
          currentState = STATE_WIN;
          updateLEDs();
          updateDisplay();
          playSoundWin();
        } else {
          updateDisplay();
        }
      } 
      // Presionar SW2 cuando la pelota está lejos de la zona verde = FALLO
      else if (ballPos > 1) {
        playSoundMiss();
        currentState = STATE_GAME_OVER;
        updateLEDs();
        updateDisplay();
        playSoundGameOver();
      }
    }

    // Movimiento temporalizado de la pelota
    if (millis() - lastMoveTime >= (unsigned long)moveDelay) {
      lastMoveTime = millis();
      ballPos += ballDir;

      // REBOTE AUTOMÁTICO EN LA PARED ROJA (Extremo final)
      if (ballPos >= NUM_LEDS - 1) {
        ballPos = NUM_LEDS - 1;
        ballDir = -1; // Invierte dirección hacia el jugador
        playSoundWallBounce();
      } 
      // SI SUPERA EL LED VERDE SIN SER GOLPEADA POR SW2 = FALLO
      else if (ballPos < 0) {
        playSoundMiss();
        currentState = STATE_GAME_OVER;
        updateLEDs();
        updateDisplay();
        playSoundGameOver();
      }

      updateLEDs();
    }
  }
}
*/