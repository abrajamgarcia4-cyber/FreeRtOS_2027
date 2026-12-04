#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_NeoPixel.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

// --- CONFIGURACIÓN DE PINES Y PANTALLA ---
#define I2C_SDA 21
#define I2C_SCL 20
#define SW1_PIN 9      // Inicio / Pausa / Reinicio
#define SW2_PIN 10      // Botón de Acción (Golpear pelota)
#define PWM_PIN 8      // Pin del Buzzer Pasivo
#define LED_PIN 1      // Pin de datos WS2812B
#define NUM_LEDS 24     // Cantidad de LEDs

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// --- TIPOS DE EVENTOS ---
enum ButtonEvent {
  BTN_NONE,
  SW1_PRESSED,
  SW2_PRESSED
};

enum SoundEffect {
  SFX_NONE,
  SFX_STOP,       // Detener sonido inmediatamente
  SFX_HIT,
  SFX_SMASH,
  SFX_TRAP,
  SFX_WALL,
  SFX_MISS,
  SFX_LEVEL_UP,
  SFX_WIN
};

enum GameState {
  STATE_IDLE,
  STATE_PLAYING,
  STATE_PAUSED,
  STATE_GAME_OVER,
  STATE_WIN
};

// --- HANDLES FREERTOS ---
QueueHandle_t xButtonQueue;
QueueHandle_t xAudioQueue;
SemaphoreHandle_t xDisplayMutex;

// --- NOTAS MUSICALES ---
#define NOTE_C4   262
#define NOTE_D4   294
#define NOTE_E4   330
#define NOTE_F4   349
#define NOTE_G4   392
#define NOTE_GS4  415
#define NOTE_A4   440
#define NOTE_AS4  466
#define NOTE_B4   494
#define NOTE_C5   523
#define NOTE_D5   587
#define NOTE_DS5  622
#define NOTE_E5   659
#define NOTE_F5   698
#define NOTE_G5   784
#define NOTE_GS5  831
#define NOTE_A5   880
#define NOTE_AS5  932
#define NOTE_B5   988
#define NOTE_C6   1047
#define NOTE_D6   1175
#define NOTE_DS6  1245
#define NOTE_E6   1319
#define NOTE_F6   1397
#define NOTE_GS6  1661
#define NOTE_G6   1568
#define NOTE_AS6  1865
#define REST      0

// Melodía Menú Principal
const int introMelody[] = { NOTE_C4, NOTE_E4, NOTE_G4, NOTE_C5, NOTE_G4, NOTE_E4, NOTE_D4, NOTE_F4, NOTE_A4, NOTE_D5, NOTE_A4, NOTE_F4 };
const int introDurations[] = { 150, 150, 150, 300, 150, 150, 150, 150, 150, 300, 150, 150 };
const int introLen = sizeof(introMelody) / sizeof(introMelody[0]);

// Melodía Juego Activo
const int gameMelody[] = { NOTE_E5, REST, NOTE_E5, REST, NOTE_C5, NOTE_E5, NOTE_G5, REST, NOTE_G4, REST };
const int gameDurations[] = { 100, 50, 100, 50, 100, 100, 150, 50, 150, 100 };
const int gameLen = sizeof(gameMelody) / sizeof(gameMelody[0]);

// Melodía Game Over
const int gameOverMelody[] = { NOTE_C5, REST, NOTE_G4, REST, NOTE_E4, REST, NOTE_A4, NOTE_B4, NOTE_A4, NOTE_G4, NOTE_E4, NOTE_C4 };
const int gameOverDurations[] = { 250, 50, 250, 50, 250, 50, 200, 200, 200, 250, 250, 500 };
const int gameOverLen = sizeof(gameOverMelody) / sizeof(gameOverMelody[0]);

// Melodía de Victoria (Super Mario Bros Fanfarria de Castillo/Banderín)
const int winMelody[] = {
  NOTE_G4, NOTE_C5, NOTE_E5, NOTE_G5, NOTE_C6, NOTE_E6,
  NOTE_G6, NOTE_E6,
  NOTE_GS4, NOTE_C5, NOTE_DS5, NOTE_GS5, NOTE_C6, NOTE_DS6,
  NOTE_GS6, NOTE_DS6,
  NOTE_AS4, NOTE_D5, NOTE_F5, NOTE_AS5, NOTE_D6, NOTE_F6,
  NOTE_AS6, NOTE_AS6, NOTE_AS6, NOTE_C6
};

const int winDurations[] = {
  75, 75, 75, 75, 75, 75,
  225, 225,
  75, 75, 75, 75, 75, 75,
  225, 225,
  75, 75, 75, 75, 75, 75,
  150, 150, 150, 600
};
const int winLen = sizeof(winMelody) / sizeof(winMelody[0]);

// --- ESTADO GLOBAL COMPARTIDO ---
volatile GameState currentState = STATE_IDLE;
volatile int currentLevel = 1;

// --- FUNCIONES DE CONTROL DE BUZZER ---
void playToneLEDC(uint32_t freq) {
  if (freq > 0) {
    tone(PWM_PIN, freq);
  } else {
    noTone(PWM_PIN);
  }
}

void stopToneLEDC() {
  noTone(PWM_PIN);
}

// --- DIBUJAR CORAZONES OLED ---
void drawHearts(int count, int x, int y) {
  for (int i = 0; i < count; i++) {
    int px = x + i * 13;
    display.fillCircle(px + 2, y + 2, 2, SSD1306_WHITE);
    display.fillCircle(px + 6, y + 2, 2, SSD1306_WHITE);
    display.fillTriangle(px, y + 3, px + 8, y + 3, px + 4, y + 8, SSD1306_WHITE);
  }
}

// --- COLORES POR NIVEL ---
uint32_t getBallColor(int lvl) {
  switch (lvl) {
    case 1:  return strip.Color(0, 0, 255);     // Azul
    case 2:  return strip.Color(0, 255, 180);   // Cyan
    case 3:  return strip.Color(180, 0, 255);   // Violeta
    default: return strip.Color(255, 140, 0);   // Amarillo / Naranja
  }
}

void flashStrip(uint32_t color, int count, int ms) {
  for (int c = 0; c < count; c++) {
    strip.fill(color);
    strip.show();
    vTaskDelay(pdMS_TO_TICKS(ms));
    strip.clear();
    strip.show();
    vTaskDelay(pdMS_TO_TICKS(ms));
  }
}

void animRainbowStep(uint16_t step) {
  for (int i = 0; i < strip.numPixels(); i++) {
    int pixelHue = (step * 256) + (i * 65536L / strip.numPixels());
    strip.setPixelColor(i, strip.gamma32(strip.ColorHSV(pixelHue)));
  }
  strip.show();
}

// ==========================================
// TAREA 1: LECTURA DE BOTONES
// ==========================================
void vTaskButtons(void *pvParameters) {
  pinMode(SW1_PIN, INPUT_PULLUP);
  pinMode(SW2_PIN, INPUT_PULLUP);

  bool lastSW1 = HIGH;
  bool lastSW2 = HIGH;
  TickType_t lastDebounce1 = 0;
  TickType_t lastDebounce2 = 0;
  const TickType_t debounceDelay = pdMS_TO_TICKS(35);

  for (;;) {
    bool readSW1 = digitalRead(SW1_PIN);
    bool readSW2 = digitalRead(SW2_PIN);
    TickType_t now = xTaskGetTickCount();

    // Debounce SW1
    if (readSW1 != lastSW1) {
      if ((now - lastDebounce1) > debounceDelay) {
        lastDebounce1 = now;
        lastSW1 = readSW1;
        if (readSW1 == LOW) {
          ButtonEvent evt = SW1_PRESSED;
          xQueueSend(xButtonQueue, &evt, 0);
        }
      }
    }

    // Debounce SW2
    if (readSW2 != lastSW2) {
      if ((now - lastDebounce2) > debounceDelay) {
        lastDebounce2 = now;
        lastSW2 = readSW2;
        if (readSW2 == LOW) {
          ButtonEvent evt = SW2_PRESSED;
          xQueueSend(xButtonQueue, &evt, 0);
        }
      }
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ==========================================
// TAREA 2: MOTOR DE AUDIO Y MÚSICA
// ==========================================
void vTaskAudio(void *pvParameters) {
  pinMode(PWM_PIN, OUTPUT);

  SoundEffect sfx = SFX_NONE;
  int noteIndex = 0;

  for (;;) {
    // 1. Corte inmediato si está pausado
    if (currentState == STATE_PAUSED) {
      stopToneLEDC();
      vTaskDelay(pdMS_TO_TICKS(30));
      continue;
    }

    // 2. Procesamiento de Eventos de Sonido prioritarios (SFX)
    if (xQueueReceive(xAudioQueue, &sfx, 0) == pdTRUE) {
      if (sfx == SFX_STOP) {
        stopToneLEDC();
        continue;
      }

      switch (sfx) {
        case SFX_HIT:
          playToneLEDC(1400); vTaskDelay(pdMS_TO_TICKS(70)); break;
        case SFX_SMASH:
          playToneLEDC(2200); vTaskDelay(pdMS_TO_TICKS(140)); break;
        case SFX_TRAP:
          playToneLEDC(450); vTaskDelay(pdMS_TO_TICKS(100)); break;
        case SFX_WALL:
          playToneLEDC(600); vTaskDelay(pdMS_TO_TICKS(35)); break;
        case SFX_MISS:
          playToneLEDC(180); vTaskDelay(pdMS_TO_TICKS(250)); break;
        case SFX_LEVEL_UP: {
          int notes[] = {NOTE_C5, NOTE_E5, NOTE_G5};
          for (int i = 0; i < 3; i++) {
            playToneLEDC(notes[i]);
            vTaskDelay(pdMS_TO_TICKS(60));
          }
          break;
        }
        case SFX_WIN: {
          noteIndex = 0; // Reiniciar índice de melodía al ganar
          break;
        }
        default: break;
      }
      stopToneLEDC();
      continue;
    }

    // 3. Reproducción por estado de juego
    if (currentState == STATE_IDLE) {
      int duration = introDurations[noteIndex];
      int note = introMelody[noteIndex];

      if (note != REST) {
        playToneLEDC(note);
        vTaskDelay(pdMS_TO_TICKS(duration * 0.8));
        stopToneLEDC();
        vTaskDelay(pdMS_TO_TICKS(duration * 0.2));
      } else {
        stopToneLEDC();
        vTaskDelay(pdMS_TO_TICKS(duration));
      }
      noteIndex = (noteIndex + 1) % introLen;
    } 
    else if (currentState == STATE_PLAYING) {
      int speedFactor = max(60, 105 - (currentLevel * 4));
      int duration = (gameDurations[noteIndex] * speedFactor) / 100;
      int note = gameMelody[noteIndex];

      if (note != REST) {
        playToneLEDC(note);
        vTaskDelay(pdMS_TO_TICKS(duration * 0.85));
        stopToneLEDC();
        vTaskDelay(pdMS_TO_TICKS(duration * 0.15));
      } else {
        stopToneLEDC();
        vTaskDelay(pdMS_TO_TICKS(duration));
      }
      noteIndex = (noteIndex + 1) % gameLen;
    } 
    else if (currentState == STATE_GAME_OVER) {
      int duration = gameOverDurations[noteIndex];
      int note = gameOverMelody[noteIndex];

      if (note != REST) {
        playToneLEDC(note);
        vTaskDelay(pdMS_TO_TICKS(duration * 0.85));
        stopToneLEDC();
        vTaskDelay(pdMS_TO_TICKS(duration * 0.15));
      } else {
        stopToneLEDC();
        vTaskDelay(pdMS_TO_TICKS(duration));
      }
      noteIndex = (noteIndex + 1) % gameOverLen;
    } 
    else if (currentState == STATE_WIN) {
      int duration = winDurations[noteIndex];
      int note = winMelody[noteIndex];

      if (note != REST) {
        playToneLEDC(note);
        vTaskDelay(pdMS_TO_TICKS(duration * 0.85));
        stopToneLEDC();
        vTaskDelay(pdMS_TO_TICKS(duration * 0.15));
      } else {
        stopToneLEDC();
        vTaskDelay(pdMS_TO_TICKS(duration));
      }
      
      noteIndex++;
      if (noteIndex >= winLen) {
        stopToneLEDC();
        vTaskDelay(pdMS_TO_TICKS(1000)); // Silencio tras finalizar la melodía
        noteIndex = winLen - 1;           // Quedar en la última nota
      }
    } 
    else {
      stopToneLEDC();
      noteIndex = 0;
      vTaskDelay(pdMS_TO_TICKS(50));
    }
  }
}

// ==========================================
// TAREA 3: LÓGICA PRINCIPAL DEL JUEGO
// ==========================================
void updateDisplayUI(int score, int lives, int level, int moveDelay, int baseSpeed, bool isSmash) {
  if (xSemaphoreTake(xDisplayMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    switch (currentState) {
      case STATE_IDLE:
        display.setTextSize(2); display.setCursor(18, 5); display.println("LED PONG");
        display.setTextSize(1); display.setCursor(10, 32); display.println("SW1: Iniciar");
        display.setCursor(10, 48); display.println("SW2: Golpear");
        break;

      case STATE_PLAYING:
        display.setTextSize(1); display.setCursor(0, 0); display.print("NV:"); display.print(level);
        display.setCursor(45, 0); display.print("PTS:"); display.print(score);
        if (isSmash) { display.setCursor(92, 0); display.print("SMASH!"); }
        display.drawFastHLine(0, 10, 128, SSD1306_WHITE);
        display.setCursor(10, 20); display.print("Vidas: ");
        drawHearts(lives, 55, 18);
        display.setCursor(15, 45); display.print("Velocidad: "); display.print(baseSpeed - moveDelay + 10);
        break;

      case STATE_PAUSED:
        display.setTextSize(2); display.setCursor(28, 18); display.println("PAUSA");
        display.setTextSize(1); display.setCursor(15, 45); display.println("SW1: Reanudar");
        break;

      case STATE_GAME_OVER:
        display.setTextSize(2); display.setCursor(10, 8); display.println("GAME OVER");
        display.setTextSize(1); display.setCursor(20, 34); display.print("Puntaje Final: "); display.print(score);
        display.setCursor(15, 50); display.println("SW1: Reiniciar");
        break;

      case STATE_WIN:
        display.setTextSize(2); display.setCursor(5, 8); display.println("VICTORIA!");
        display.setTextSize(1); display.setCursor(20, 34); display.print("Puntaje Final: "); display.print(score);
        display.setCursor(15, 50); display.println("SW1: Reiniciar");
        break;
    }
    display.display();
    xSemaphoreGive(xDisplayMutex);
  }
}

void updateLEDStrip(int ballPos, int ballDir, int obstaclePos, int level) {
  strip.clear();
  strip.setPixelColor(0, strip.Color(0, 255, 0));
  strip.setPixelColor(NUM_LEDS - 1, strip.Color(255, 0, 0));

  if (currentState == STATE_PLAYING || currentState == STATE_PAUSED) {
    if (obstaclePos > 1 && obstaclePos < NUM_LEDS - 1) {
      strip.setPixelColor(obstaclePos, strip.Color(255, 255, 0));
    }

    uint32_t ballColor = getBallColor(level);
    uint8_t r = (uint8_t)(ballColor >> 16);
    uint8_t g = (uint8_t)(ballColor >> 8);
    uint8_t b = (uint8_t)ballColor;

    if (ballPos >= 0 && ballPos < NUM_LEDS) {
      strip.setPixelColor(ballPos, ballColor);
    }

    int tail1 = ballPos - ballDir;
    if (tail1 > 0 && tail1 < NUM_LEDS - 1 && tail1 != obstaclePos) {
      strip.setPixelColor(tail1, strip.Color(r / 2, g / 2, b / 2));
    }

    int tail2 = ballPos - (2 * ballDir);
    if (tail2 > 0 && tail2 < NUM_LEDS - 1 && tail2 != obstaclePos) {
      strip.setPixelColor(tail2, strip.Color(r / 5, g / 5, b / 5));
    }
  }
  strip.show();
}

void vTaskGame(void *pvParameters) {
  int ballPos = 0;
  int ballDir = 1;
  int baseSpeed = 160;
  int moveDelay = baseSpeed;
  int minDelay = 25;
  int score = 0;
  int lives = 3;
  const int maxLives = 3;
  const int maxScoreToWin = 15;
  int obstaclePos = -1;
  bool isSmash = false;
  uint16_t rainbowStep = 0;

  TickType_t lastMoveTick = xTaskGetTickCount();

  auto spawnObstacle = [&](int lvl) {
    if (lvl >= 3) obstaclePos = random(6, NUM_LEDS - 4);
    else obstaclePos = -1;
  };

  auto triggerAudio = [](SoundEffect sfx) {
    xQueueSendToFront(xAudioQueue, &sfx, 0);
  };

  auto handleMiss = [&]() {
    lives--;
    flashStrip(strip.Color(255, 0, 0), 2, 70);
    triggerAudio(SFX_MISS);

    if (lives <= 0) {
      currentState = STATE_GAME_OVER;
    } else {
      ballPos = 0;
      ballDir = 1;
      isSmash = false;
      spawnObstacle(currentLevel);
      lastMoveTick = xTaskGetTickCount();
    }
    updateLEDStrip(ballPos, ballDir, obstaclePos, currentLevel);
    updateDisplayUI(score, lives, currentLevel, moveDelay, baseSpeed, isSmash);
  };

  auto resetGame = [&]() {
    score = 0;
    currentLevel = 1;
    lives = maxLives;
    moveDelay = baseSpeed;
    ballPos = 0;
    ballDir = 1;
    isSmash = false;
    obstaclePos = -1;
    currentState = STATE_PLAYING;
    triggerAudio(SFX_STOP);
    updateDisplayUI(score, lives, currentLevel, moveDelay, baseSpeed, isSmash);
  };

  updateDisplayUI(score, lives, currentLevel, moveDelay, baseSpeed, isSmash);

  for (;;) {
    ButtonEvent evt;

    // Procesar Entradas de Botones
    if (xQueueReceive(xButtonQueue, &evt, 0) == pdTRUE) {
      if (evt == SW1_PRESSED) {
        if (currentState == STATE_IDLE || currentState == STATE_GAME_OVER || currentState == STATE_WIN) {
          resetGame();
        } else if (currentState == STATE_PLAYING) {
          currentState = STATE_PAUSED;
          triggerAudio(SFX_STOP);
          updateDisplayUI(score, lives, currentLevel, moveDelay, baseSpeed, isSmash);
        } else if (currentState == STATE_PAUSED) {
          currentState = STATE_PLAYING;
          updateDisplayUI(score, lives, currentLevel, moveDelay, baseSpeed, isSmash);
        }
      } 
      else if (evt == SW2_PRESSED && currentState == STATE_PLAYING) {
        if (ballPos == 0 && ballDir == -1) {
          score += 2;
          isSmash = true;
          ballDir = 1;
          int nextLvl = (score / 3) + 1;
          if (nextLvl > currentLevel) {
            currentLevel = nextLvl;
            triggerAudio(SFX_LEVEL_UP);
            spawnObstacle(currentLevel);
          }
          moveDelay = max(minDelay, (baseSpeed - (score * 6)) / 2);
          flashStrip(strip.Color(0, 255, 0), 2, 40);
          triggerAudio(SFX_SMASH);

          if (score >= maxScoreToWin) {
            currentState = STATE_WIN;
            updateDisplayUI(score, lives, currentLevel, moveDelay, baseSpeed, isSmash);
            triggerAudio(SFX_WIN);
          } else {
            updateDisplayUI(score, lives, currentLevel, moveDelay, baseSpeed, isSmash);
          }
        } 
        else if (ballPos == 1 && ballDir == -1) {
          score++;
          isSmash = false;
          ballDir = 1;
          int nextLvl = (score / 3) + 1;
          if (nextLvl > currentLevel) {
            currentLevel = nextLvl;
            triggerAudio(SFX_LEVEL_UP);
            spawnObstacle(currentLevel);
          }
          moveDelay = max(minDelay, baseSpeed - (score * 6));
          flashStrip(strip.Color(0, 255, 0), 1, 50);
          triggerAudio(SFX_HIT);

          if (score >= maxScoreToWin) {
            currentState = STATE_WIN;
            updateDisplayUI(score, lives, currentLevel, moveDelay, baseSpeed, isSmash);
            triggerAudio(SFX_WIN);
          } else {
            updateDisplayUI(score, lives, currentLevel, moveDelay, baseSpeed, isSmash);
          }
        } 
        else if (ballPos > 1) {
          handleMiss();
        }
      }
    }

    // Actualización visual según estado
    if (currentState == STATE_IDLE) {
      updateLEDStrip(ballPos, ballDir, obstaclePos, currentLevel);
    } 
    else if (currentState == STATE_WIN) {
      rainbowStep += 4;
      animRainbowStep(rainbowStep);
    }
    else if (currentState == STATE_PLAYING) {
      TickType_t now = xTaskGetTickCount();
      if ((now - lastMoveTick) >= pdMS_TO_TICKS(moveDelay)) {
        lastMoveTick = now;
        ballPos += ballDir;

        if (obstaclePos != -1 && ballPos == obstaclePos) {
          triggerAudio(SFX_TRAP);
          if (random(0, 2) == 0) ballDir *= -1;
          else moveDelay = max(minDelay, moveDelay / 2);
          obstaclePos = -1;
        }

        if (ballPos >= NUM_LEDS - 1) {
          ballPos = NUM_LEDS - 1;
          ballDir = -1;
          isSmash = false;
          triggerAudio(SFX_WALL);
        } else if (ballPos < 0) {
          handleMiss();
        }

        updateLEDStrip(ballPos, ballDir, obstaclePos, currentLevel);
      }
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ==========================================
// SETUP Y LOOP PRINCIPAL
// ==========================================
void setup() {
  Wire.begin(I2C_SDA, I2C_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    for (;;);
  }

  strip.begin();
  strip.setBrightness(50);
  strip.show();

  // Creación de primitivas FreeRTOS
  xButtonQueue  = xQueueCreate(10, sizeof(ButtonEvent));
  xAudioQueue   = xQueueCreate(10, sizeof(SoundEffect));
  xDisplayMutex = xSemaphoreCreateMutex();

  // Creación de Tareas
  xTaskCreate(vTaskButtons, "ButtonsTask", 2048, NULL, 2, NULL);
  xTaskCreate(vTaskAudio,   "AudioTask",   2048, NULL, 1, NULL);
  xTaskCreate(vTaskGame,    "GameTask",    4096, NULL, 3, NULL);
}

void loop() {
  vTaskDelete(NULL);
}