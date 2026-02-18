/*
 * 🐣 PETIT COMPAGNON - Creature virtuelle pour TTGO T-Display
 * 
 * Matériel: TTGO T-Display (ESP32 + écran 135x240)
 * Bouton gauche: GPIO 2
 * Bouton droit: GPIO 15
 * Deep sleep: GPIO 13
 * 
 * Navigation:
 * - Bouton GAUCHE: Déplacer curseur
 * - Bouton DROIT: Valider
 * 
 * Auteur: Max
 * Licence: MIT
 */

#include <TFT_eSPI.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_adc_cal.h>
#include <time.h>
#include <Preferences.h>

// ============== CONFIGURATION ==============
#define SCREEN_WIDTH 240
#define SCREEN_HEIGHT 135

#define BTN_LEFT 2
#define BTN_RIGHT 15
#define SLEEP_PIN 13
#define ADC_PIN 34  // Pin batterie TTGO T-Display

#define WIFI_SSID "VOTRE_SSID_ICI"
#define WIFI_PASSWORD "VOTRE_MOT_DE_PASSE_ICI"

// Serveur NTP
#define NTP_SERVER "pool.ntp.org"
#define GMT_OFFSET 3600      // UTC+1 (France)
#define DAYLIGHT_OFFSET 3600 // Heure d'été

// Version du programme (incrémenter pour réinitialiser les données)
#define PROGRAM_VERSION 17

// Timing
#define DEBOUNCE_MS 50
#define LONG_PRESS_MS 800
#define SAVE_INTERVAL 60000
#define ANIMATION_SPEED 400

// Configuration des boutons
// Si vos boutons sont actifs HIGH (pressé = HIGH), mettez true
// Si vos boutons sont actifs LOW (pressé = LOW), mettez false
#define BTN_ACTIVE_HIGH false

// Heures de sommeil
#define SLEEP_START_HOUR 19
#define SLEEP_START_MIN 30
#define WAKE_HOUR 8
#define WAKE_MIN 0

// ============== COULEURS (RGB565) ==============
#define COL_BG        0x0000  // Noir
#define COL_BG_LIGHT  0x18E3  // Gris foncé
#define COL_TEXT      0xFFFF  // Blanc
#define COL_TEXT_DIM  0x8410  // Gris
#define COL_ACCENT    0x07FF  // Cyan
#define COL_HAPPY     0x07E0  // Vert
#define COL_WARNING   0xFD20  // Orange
#define COL_DANGER    0xF800  // Rouge
#define COL_LOVE      0xF81F  // Magenta/Rose
#define COL_SLEEP     0x1082  // Bleu nuit profond
#define COL_FOOD      0x2F05  // Vert salade
#define COL_CLEAN     0x5DDF  // Bleu eau
#define COL_PLAY      0xFFE0  // Jaune
#define COL_MEET      0xFD60  // Orange chair
#define COL_BATTERY   0x07E0  // Vert

// ============== STRUCTURES ==============
enum GameState {
  STATE_BOOT,
  STATE_MAIN,
  STATE_ACTION,
  STATE_SLEEP,
  STATE_MEET,
  STATE_EVOLVE,
  STATE_DEEPSLEEP_ANIM,
  STATE_MINIGAME
};

enum MenuOption {
  MENU_FEED = 0,
  MENU_PLAY,
  MENU_CLEAN,
  MENU_LOVE,
  MENU_MEET,
  MENU_COUNT
};

enum PetStage {
  // Oeuf
  STAGE_EGG = 0,
  
  // Bebe (4 variantes)
  STAGE_BABY,
  STAGE_BABY_SQUARE,    // Carre bleu
  STAGE_BABY_TRIANGLE,  // Triangle rouge
  STAGE_BABY_CIRCLE,    // Rond jaune
  
  // Enfant (4 variantes)
  STAGE_CHILD,
  STAGE_CHILD_SQUARE,
  STAGE_CHILD_TRIANGLE,
  STAGE_CHILD_CIRCLE,
  
  // Ado (4 variantes)
  STAGE_TEEN,
  STAGE_TEEN_SQUARE,
  STAGE_TEEN_TRIANGLE,
  STAGE_TEEN_CIRCLE,
  
  // Adulte (4 variantes)
  STAGE_ADULT,
  STAGE_ADULT_SQUARE,
  STAGE_ADULT_TRIANGLE,
  STAGE_ADULT_CIRCLE,  // Forme finale !
  
  STAGE_COUNT  // = 17 stades
};

struct PetData {
  uint8_t version;        // Version du programme
  char name[16];
  uint8_t hunger;
  uint8_t happiness;
  uint8_t energy;
  uint8_t cleanliness;
  uint8_t love;
  uint16_t age;
  uint32_t birthTime;
  uint32_t lastCare;
  uint32_t lastSave;
  uint32_t savedTime;     // Heure sauvegardée (timestamp)
  PetStage stage;
  uint8_t personality;
  bool isNew;
  uint8_t actionsToday;   // Nombre d'activités faites aujourd'hui
  uint8_t lastActionDay;  // Jour de la dernière activité (pour reset quotidien)
  uint8_t evolutionProgress; // Progression vers prochaine évolution (0-100)
  uint8_t evolutionsToday;   // Nombre d'évolutions aujourd'hui (max 3)
  uint32_t napEndTime;       // Timestamp de fin de sieste (0 = pas de sieste)
};

struct MeetData {
  char name[16];
  uint8_t stage;
  uint8_t personality;
  uint8_t happiness;
};

// ============== VARIABLES GLOBALES ==============
TFT_eSPI tft = TFT_eSPI();
TFT_eSprite sprite = TFT_eSprite(&tft);
Preferences prefs;

PetData pet;
GameState currentState = STATE_BOOT;
MenuOption selectedMenu = MENU_FEED;

// Boutons
bool btnLeftPressed = false;
bool btnRightPressed = false;
bool btnLeftLong = false;
bool btnRightLong = false;
unsigned long btnLeftTime = 0;
unsigned long btnRightTime = 0;

// Timing
unsigned long lastUpdate = 0;
unsigned long lastAnimation = 0;
unsigned long lastSave = 0;
int animFrame = 0;
bool needsRedraw = true;

// WiFi/Time
bool wifiConnected = false;
bool timeSync = false;
struct tm timeInfo;
uint32_t bootTime = 0;

// Batterie
int batteryPercent = 100;
unsigned long lastBatteryCheck = 0;

// ESP-NOW
bool espNowReady = false;
bool meetingInProgress = false;
MeetData receivedPet;
bool petReceived = false;

// Animation deep sleep
int deepSleepFrame = 0;

// ============== MINI-JEUX ==============
enum MiniGameType {
  GAME_CATCH_STAR = 0,   // Attraper l'étoile (gauche ou droite)
  GAME_STOP_BAR,         // Arrêter la barre dans la zone
  GAME_SIMON,            // Reproduire la séquence
  GAME_TAP_HEART,        // Taper sur le cœur du bon côté
  GAME_CATCH,            // Attraper les cadeaux qui tombent
  GAME_COUNT
};

// Variables mini-jeu
MiniGameType currentGame;
int gamePhase = 0;        // Phase du jeu (intro, jeu, résultat)
int gameScore = 0;        // Score actuel
int gameTarget = 0;       // Cible à atteindre
int gameTimer = 0;        // Timer du jeu
int gameData[10];         // Données génériques du jeu
int gameDataIndex = 0;    // Index dans les données
unsigned long gameStartTime = 0;
unsigned long gameLastUpdate = 0;
bool gameWon = false;
float gameBarPos = 0;     // Position de la barre (STOP_BAR)
int gameBarDir = 1;       // Direction de la barre
int playerPos = 0;        // Position du joueur (CATCH)
int giftX[5];             // Position X des cadeaux
int giftY[5];             // Position Y des cadeaux
int giftActive[5];        // Cadeau actif ?
int heartSide = 0;        // Côté du cœur (TAP_HEART)
unsigned long heartTime = 0; // Temps d'apparition du cœur

// ============== FONCTIONS UTILITAIRES ==============

void initPet() {
  pet.version = PROGRAM_VERSION;
  strcpy(pet.name, "Petit");
  // Stats initiales basses pour avoir des choses à faire au démarrage
  pet.hunger = 40;       // A faim
  pet.happiness = 35;    // Veut jouer !
  pet.energy = 100;
  pet.cleanliness = 50;  // Un peu sale
  pet.love = 0;
  pet.age = 0;
  pet.birthTime = 0;
  pet.lastCare = 0;
  pet.lastSave = 0;
  pet.savedTime = 0;
  pet.stage = STAGE_EGG;
  pet.personality = random(4);
  pet.isNew = true;
  pet.actionsToday = 0;
  pet.lastActionDay = 0;
  pet.evolutionProgress = 0;
  pet.evolutionsToday = 0;
  pet.napEndTime = 0;
}

void savePet() {
  // Sauvegarder l'heure actuelle
  time_t now;
  time(&now);
  pet.savedTime = now;
  
  prefs.begin("compagnon", false);
  prefs.putBytes("pet", &pet, sizeof(PetData));
  prefs.end();
  pet.lastSave = millis();
}

bool loadPet() {
  prefs.begin("compagnon", true);
  size_t len = prefs.getBytes("pet", &pet, sizeof(PetData));
  prefs.end();
  
  // Vérifier si les données sont valides ET si la version correspond
  if (len == sizeof(PetData) && !pet.isNew && pet.version == PROGRAM_VERSION) {
    Serial.println("Pet charge - version OK");
    return true;
  }
  
  // Version différente ou données invalides = réinitialiser
  Serial.println("Nouvelle version ou donnees invalides - reinitialisation");
  return false;
}

// Lecture de la batterie (TTGO T-Display)
int readBattery() {
  uint32_t raw = 0;
  for (int i = 0; i < 16; i++) {
    raw += analogRead(ADC_PIN);
  }
  raw /= 16;
  
  // Conversion en tension (avec diviseur de tension du TTGO)
  float voltage = (raw / 4095.0) * 3.3 * 2.0;
  
  // Conversion en pourcentage (3.0V = 0%, 4.2V = 100%)
  int percent = (int)((voltage - 3.0) / 1.2 * 100);
  percent = constrain(percent, 0, 100);
  
  return percent;
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 15) {
    delay(400);
    attempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    
    // Synchronisation NTP
    configTime(GMT_OFFSET, DAYLIGHT_OFFSET, NTP_SERVER);
    delay(1000);
    
    if (getLocalTime(&timeInfo)) {
      timeSync = true;
      // Mettre a jour savedTime avec l'heure actuelle
      time_t now;
      time(&now);
      pet.savedTime = now;
    }
  } else {
    // Pas de WiFi : utiliser l'heure sauvegardee (temps offline ne pourra pas etre calcule)
    if (pet.savedTime > 0) {
      bootTime = millis();
      struct timeval tv;
      tv.tv_sec = pet.savedTime;
      tv.tv_usec = 0;
      settimeofday(&tv, NULL);
      timeSync = true;
    }
  }
}

// Callback ESP-NOW
void onDataReceived(const uint8_t *mac, const uint8_t *data, int len) {
  if (len == sizeof(MeetData)) {
    memcpy(&receivedPet, data, sizeof(MeetData));
    petReceived = true;
  }
}

void initESPNow() {
  if (esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(onDataReceived);
    espNowReady = true;
  }
}

void broadcastPet() {
  if (!espNowReady) return;
  
  MeetData myData;
  strncpy(myData.name, pet.name, 16);
  myData.stage = pet.stage;
  myData.personality = pet.personality;
  myData.happiness = pet.happiness;
  
  uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_now_peer_info_t peerInfo;
  memset(&peerInfo, 0, sizeof(peerInfo));
  memcpy(peerInfo.peer_addr, broadcastAddr, 6);
  peerInfo.channel = 0;
  peerInfo.encrypt = false;
  
  if (!esp_now_is_peer_exist(broadcastAddr)) {
    esp_now_add_peer(&peerInfo);
  }
  
  esp_now_send(broadcastAddr, (uint8_t*)&myData, sizeof(MeetData));
}

bool isSleepTime() {
  if (!getLocalTime(&timeInfo)) {
    return false;
  }
  
  int currentMinutes = timeInfo.tm_hour * 60 + timeInfo.tm_min;
  int sleepStart = SLEEP_START_HOUR * 60 + SLEEP_START_MIN;
  int wakeTime = WAKE_HOUR * 60 + WAKE_MIN;
  
  if (currentMinutes >= sleepStart || currentMinutes < wakeTime) {
    return true;
  }
  return false;
}

void updateStats() {
  static unsigned long lastStatsUpdate = 0;
  unsigned long now = millis();
  
  // Mise a jour toutes les 2 minutes (120000 ms)
  // Perte de 1 point par stat a chaque fois
  // = 100 points perdus en 200 minutes (~3h20)
  if (now - lastStatsUpdate < 120000) return;
  lastStatsUpdate = now;
  
  // Baisse GARANTIE de chaque stat (pas de random!)
  if (pet.happiness > 0) pet.happiness--;
  if (pet.hunger > 0) pet.hunger--;
  if (pet.cleanliness > 0) pet.cleanliness--;
  if (pet.love > 0) pet.love--;
  
  // Energie se regenere la nuit
  if (isSleepTime() && pet.energy < 100) {
    pet.energy = min(100, pet.energy + 5);
  }
  
  checkEvolution();
}

// Vérifier si le personnage est en sieste
bool isNapping() {
  if (pet.napEndTime == 0) return false;
  time_t now;
  time(&now);
  return now < pet.napEndTime;
}

// Obtenir le temps de sieste restant en secondes
int getNapTimeLeft() {
  if (!isNapping()) return 0;
  time_t now;
  time(&now);
  return pet.napEndTime - now;
}

// Calculer les points de progression basés sur le besoin réel
// Plus le besoin est bas, plus ça donne de points
int calculateProgressFromNeed(int statBefore, int statAfter, int maxGain) {
  // Calculer combien on a rempli
  int filled = statAfter - statBefore;
  if (filled <= 0) return 0;
  
  int points = 0;
  
  // Parcourir chaque point rempli et calculer sa valeur
  for (int i = statBefore; i < statAfter; i++) {
    if (i < 33) {
      // Premier tiers : valeur maximale
      points += 1;
    } else if (i < 66) {
      // Deuxième tiers : valeur moyenne
      if ((i - statBefore) % 3 == 0) points += 1;
    } else {
      // Dernier tiers : valeur faible
      points += 1;
    }
  }
  
  // Limiter au gain maximum et ajuster selon le nombre d'évolutions déjà faites
  // Plus on a évolué, plus c'est difficile d'évoluer à nouveau
  int difficultyMultiplier = 100 - (pet.evolutionsToday * 35);  // 100%, 75%, 50%
  points = (points * difficultyMultiplier) / 100;
  
  return min(points / 2, 8);
}

// Ajouter de la progression d'évolution
void addEvolutionProgress(int statType, int statBefore, int statAfter) {
  // Ne pas ajouter si déjà au stade final
  if (pet.stage >= STAGE_ADULT_CIRCLE) return;
  
  // Ne pas ajouter si en sieste
  if (isNapping()) return;
  
  // Ne pas ajouter si 3 évolutions aujourd'hui
  if (pet.evolutionsToday >= 3) return;
  
  // Calculer les points basés sur le besoin réel
  int points = calculateProgressFromNeed(statBefore, statAfter, 8);
  
  // Ajouter la progression
  int newProgress = pet.evolutionProgress + points;
  
  // Si atteint 100, évoluer !
  if (newProgress >= 100) {
    pet.stage = (PetStage)(pet.stage + 1);
    pet.evolutionProgress = 0;
    pet.evolutionsToday++;
    
    // Démarrer une sieste après l'évolution
    // Durée : 2 minutes pour la 1ère évolution, 3 min pour la 2ème, 4 min pour la 3ème
    time_t now;
    time(&now);
    int napDuration = 180 + (pet.evolutionsToday - 1) * 60;  // 120s, 180s, 240s
    pet.napEndTime = now + napDuration;
    
    currentState = STATE_EVOLVE;
    needsRedraw = true;
  } else {
    pet.evolutionProgress = newProgress;
  }
}

// Ajouter progression spéciale pour l'œuf (juste basé sur l'amour)
void addEggProgress(int amount) {
  if (pet.stage != STAGE_EGG) return;
  
  int newProgress = pet.evolutionProgress + 8;
  
  if (newProgress >= 100) {
    pet.stage = STAGE_BABY;
    pet.evolutionProgress = 0;
    // Pas de sieste après l'éclosion !
    currentState = STATE_EVOLVE;
    needsRedraw = true;
  } else {
    pet.evolutionProgress = newProgress;
  }
}

void checkEvolution() {
  time_t now;
  time(&now);
  
  if (pet.birthTime == 0) {
    pet.birthTime = now;
  }
  
  uint32_t ageSeconds = now - pet.birthTime;
  pet.age = ageSeconds / 86400;  // Âge en jours
  
  // Récupérer le jour actuel (0-365)
  struct tm* timeinfo = localtime(&now);
  uint8_t currentDay = timeinfo->tm_yday;
  
  // Reset des compteurs si nouveau jour
  if (currentDay != pet.lastActionDay) {
    pet.actionsToday = 0;
    pet.evolutionsToday = 0;
    pet.lastActionDay = currentDay;
    pet.napEndTime = 0;  // Annuler la sieste si nouveau jour
    
    // Bonus de début de journée : les stats baissent
    if (pet.hunger > 25) pet.hunger -= 20;
    if (pet.happiness > 20) pet.happiness -= 25;
    if (pet.cleanliness > 35) pet.cleanliness -= 20;
  }
}

void calculateOfflineTime(uint32_t oldSavedTime) {
  if (oldSavedTime == 0) return;
  
  time_t now;
  time(&now);
  
  // Calculer le temps ecoule depuis la derniere sauvegarde
  uint32_t elapsedSeconds = now - oldSavedTime;
  
  // Securite: si le temps est negatif ou enorme, ignorer
  if (elapsedSeconds > 86400 * 7) {  // Plus de 7 jours = probablement une erreur
    Serial.println("Temps offline invalide, ignore");
    return;
  }
  
  // Convertir en minutes
  uint32_t elapsedMinutes = elapsedSeconds / 60;
  
  // Calculer la perte de stats (1 point toutes les 2 minutes)
  uint32_t statsLoss = elapsedMinutes / 2;
  
  // Limiter la perte max a 100 (pas besoin de plus)
  if (statsLoss > 100) statsLoss = 100;
  
  // Appliquer la perte a chaque stat
  if (pet.happiness > statsLoss) {
    pet.happiness -= statsLoss;
  } else {
    pet.happiness = 0;
  }
  
  if (pet.hunger > statsLoss) {
    pet.hunger -= statsLoss;
  } else {
    pet.hunger = 0;
  }
  
  if (pet.cleanliness > statsLoss) {
    pet.cleanliness -= statsLoss;
  } else {
    pet.cleanliness = 0;
  }
  
  if (pet.love > statsLoss) {
    pet.love -= statsLoss;
  } else {
    pet.love = 0;
  }
  
  // L'energie se regenere pendant le sommeil
  pet.energy = 100;
  
  // Debug
  Serial.print("Temps hors ligne: ");
  Serial.print(elapsedMinutes);
  Serial.print(" min, perte stats: ");
  Serial.println(statsLoss);
}

// ============== GESTION DES BOUTONS ==============

void readButtons() {
  static bool lastLeft = !BTN_ACTIVE_HIGH;
  static bool lastRight = !BTN_ACTIVE_HIGH;
  static unsigned long lastDebounceLeft = 0;
  static unsigned long lastDebounceRight = 0;
  static bool leftWasPressed = false;
  static bool rightWasPressed = false;
  
  // Lecture des boutons (inverser si actif HIGH)
  bool readLeft = digitalRead(BTN_LEFT);
  bool readRight = digitalRead(BTN_RIGHT);
  
  // Déterminer si pressé selon la polarité configurée
  bool leftPressed = BTN_ACTIVE_HIGH ? (readLeft == HIGH) : (readLeft == LOW);
  bool rightPressed = BTN_ACTIVE_HIGH ? (readRight == HIGH) : (readRight == LOW);
  
  unsigned long now = millis();
  
  btnLeftPressed = false;
  btnRightPressed = false;
  btnLeftLong = false;
  btnRightLong = false;
  
  // Bouton gauche
  if (readLeft != lastLeft) {
    lastDebounceLeft = now;
  }
  if ((now - lastDebounceLeft) > DEBOUNCE_MS) {
    if (leftPressed && !leftWasPressed) {
      // Bouton vient d'être pressé
      btnLeftTime = now;
      leftWasPressed = true;
    }
    if (!leftPressed && leftWasPressed) {
      // Bouton vient d'être relâché
      if ((now - btnLeftTime) > LONG_PRESS_MS) {
        btnLeftLong = true;
      } else {
        btnLeftPressed = true;
      }
      leftWasPressed = false;
    }
  }
  lastLeft = readLeft;
  
  // Bouton droit
  if (readRight != lastRight) {
    lastDebounceRight = now;
  }
  if ((now - lastDebounceRight) > DEBOUNCE_MS) {
    if (rightPressed && !rightWasPressed) {
      // Bouton vient d'être pressé
      btnRightTime = now;
      rightWasPressed = true;
    }
    if (!rightPressed && rightWasPressed) {
      // Bouton vient d'être relâché
      if ((now - btnRightTime) > LONG_PRESS_MS) {
        btnRightLong = true;
      } else {
        btnRightPressed = true;
      }
      rightWasPressed = false;
    }
  }
  lastRight = readRight;
}

// ============== DESSIN DES ICÔNES ==============

// Dessiner une jolie feuille (nourriture)
void drawLeafIcon(int x, int y, int size, bool selected) {
  uint16_t col = selected ? COL_FOOD : COL_TEXT_DIM;
  uint16_t colDark = selected ? 0x1F03 : COL_BG_LIGHT;
  
  int cx = x + size / 2;
  int cy = y + size / 2;
  
  // Forme de feuille pointue (ovale incliné avec pointe)
  // Corps de la feuille
  sprite.fillEllipse(cx, cy + 1, size/2 - 2, size/3, col);
  
  // Pointe en haut
  sprite.fillTriangle(cx - size/4, cy - size/6, cx + size/4, cy - size/6, cx, y + 1, col);
  
  // Pointe en bas (tige)
  sprite.fillTriangle(cx - 2, cy + size/3, cx + 2, cy + size/3, cx, y + size - 2, colDark);
  
  // Nervure centrale
  sprite.drawLine(cx, y + 3, cx, y + size - 3, colDark);
  
  // Nervures latérales (style feuille)
  sprite.drawLine(cx, cy - 2, cx - size/4, cy + 2, colDark);
  sprite.drawLine(cx, cy - 2, cx + size/4, cy + 2, colDark);
  sprite.drawLine(cx, cy + 3, cx - size/4, cy + 6, colDark);
  sprite.drawLine(cx, cy + 3, cx + size/4, cy + 6, colDark);
}

// Dessiner un dé
void drawDiceIcon(int x, int y, int size, bool selected) {
  uint16_t col = selected ? COL_PLAY : COL_TEXT_DIM;
  
  // Carré arrondi
  sprite.fillRoundRect(x + 1, y + 1, size - 2, size - 2, 3, col);
  
  // Points du dé (face 5)
  uint16_t dotCol = selected ? COL_BG : COL_BG_LIGHT;
  int dotSize = size / 6;
  int margin = size / 4;
  
  // Centre
  sprite.fillCircle(x + size/2, y + size/2, dotSize, dotCol);
  // Coins
  sprite.fillCircle(x + margin, y + margin, dotSize, dotCol);
  sprite.fillCircle(x + size - margin, y + margin, dotSize, dotCol);
  sprite.fillCircle(x + margin, y + size - margin, dotSize, dotCol);
  sprite.fillCircle(x + size - margin, y + size - margin, dotSize, dotCol);
}

// Dessiner une goutte d'eau
void drawDropIcon(int x, int y, int size, bool selected) {
  uint16_t col = selected ? COL_CLEAN : COL_TEXT_DIM;
  uint16_t colLight = selected ? 0xAFFF : COL_BG_LIGHT;
  
  // Forme de goutte
  int cx = x + size/2;
  int tipY = y + 2;
  int bottomY = y + size - 3;
  int radius = size/3;
  
  // Triangle du haut
  sprite.fillTriangle(cx, tipY, cx - radius, y + size/2, cx + radius, y + size/2, col);
  // Cercle du bas
  sprite.fillCircle(cx, bottomY - radius + 2, radius, col);
  // Reflet
  sprite.fillCircle(cx - radius/2, bottomY - radius, radius/4, colLight);
}

// Dessiner un cœur
void drawHeartIcon(int x, int y, int size, bool selected) {
  uint16_t col = selected ? COL_LOVE : COL_TEXT_DIM;
  
  int cx = x + size/2;
  int r = size/4;
  
  // Deux cercles en haut
  sprite.fillCircle(cx - r + 1, y + r + 2, r, col);
  sprite.fillCircle(cx + r - 1, y + r + 2, r, col);
  // Triangle en bas
  sprite.fillTriangle(x + 2, y + r + 2, x + size - 2, y + r + 2, cx, y + size - 2, col);
}

// Dessiner deux têtes souriantes (rencontre)
void drawMeetIcon(int x, int y, int size, bool selected) {
  uint16_t col = selected ? COL_MEET : COL_TEXT_DIM;
  uint16_t eyeCol = selected ? TFT_BLACK : COL_BG_LIGHT;
  uint16_t cheekCol = selected ? TFT_MAGENTA : COL_TEXT_DIM;
  
  int headSize = size / 3;
  int spacing = size / 6;
  
  // Tête gauche
  int x1 = x + size/4;
  int y1 = y + size/2;
  sprite.fillCircle(x1, y1, headSize, col);
  // Yeux
  sprite.fillCircle(x1 - headSize/3, y1 - headSize/4, 2, eyeCol);
  sprite.fillCircle(x1 + headSize/3, y1 - headSize/4, 2, eyeCol);
  // Joues
  sprite.fillCircle(x1 - headSize/2, y1 + headSize/4, 2, cheekCol);
  sprite.fillCircle(x1 + headSize/2, y1 + headSize/4, 2, cheekCol);
  // Sourire
  if (selected) {
    sprite.drawLine(x1 - headSize/3, y1 + headSize/3, x1, y1 + headSize/2, eyeCol);
    sprite.drawLine(x1, y1 + headSize/2, x1 + headSize/3, y1 + headSize/3, eyeCol);
  }
  
  // Tête droite
  int x2 = x + 3*size/4;
  int y2 = y + size/2;
  sprite.fillCircle(x2, y2, headSize, col);
  // Yeux
  sprite.fillCircle(x2 - headSize/3, y2 - headSize/4, 2, eyeCol);
  sprite.fillCircle(x2 + headSize/3, y2 - headSize/4, 2, eyeCol);
  // Joues
  sprite.fillCircle(x2 - headSize/2, y2 + headSize/4, 2, cheekCol);
  sprite.fillCircle(x2 + headSize/2, y2 + headSize/4, 2, cheekCol);
  // Sourire
  if (selected) {
    sprite.drawLine(x2 - headSize/3, y2 + headSize/3, x2, y2 + headSize/2, eyeCol);
    sprite.drawLine(x2, y2 + headSize/2, x2 + headSize/3, y2 + headSize/3, eyeCol);
  }
}

// Dessiner l'icône batterie
void drawBatteryIcon(int x, int y, int percent) {
  uint16_t col;
  if (percent > 50) col = COL_BATTERY;
  else if (percent > 20) col = COL_WARNING;
  else col = COL_DANGER;
  
  // Contour batterie
  sprite.drawRoundRect(x, y + 1, 18, 10, 2, COL_TEXT_DIM);
  // Borne +
  sprite.fillRect(x + 18, y + 3, 2, 6, COL_TEXT_DIM);
  
  // Niveau
  int barW = (14 * percent) / 100;
  if (barW > 0) {
    sprite.fillRect(x + 2, y + 3, barW, 6, col);
  }
}

// Dessiner la barre de progression d'évolution (verticale à droite)
void drawEvolutionBar() {
  int barX = SCREEN_WIDTH - 12;
  int barY = 18;
  int barH = 85;
  int barW = 8;
  
  // Si en sieste, afficher le timer de sieste
  if (isNapping()) {
    int napLeft = getNapTimeLeft();
    int napTotal = 180 + (pet.evolutionsToday - 1) * 60;
    int napProgress = ((napTotal - napLeft) * barH) / napTotal;
    
    // Fond de la barre (bleu nuit)
    sprite.fillRoundRect(barX, barY, barW, barH, 3, 0x0010);
    
    // Progression de la sieste (du bas vers le haut)
    if (napProgress > 0) {
      sprite.fillRoundRect(barX + 1, barY + barH - napProgress, barW - 2, napProgress, 2, 0x001F);
    }
    
    // Z animés pour montrer la sieste
    int zOffset = (animFrame % 8);
    sprite.setTextColor(COL_TEXT);
    sprite.setTextSize(1);
    
    // Petit Z
    sprite.setCursor(barX + 1, barY + barH - 15 - zOffset);
    sprite.print("z");
    
    // Z moyen
    if (zOffset > 2) {
      sprite.setCursor(barX - 1, barY + barH - 30 - zOffset/2);
      sprite.print("Z");
    }
    
    // Grand Z
    if (zOffset > 4) {
      sprite.setCursor(barX + 2, barY + barH - 45 - zOffset/3);
      sprite.print("z");
    }
    
    // Temps restant en minutes
    int minsLeft = (napLeft + 59) / 60;
    sprite.setTextSize(1);
    sprite.setTextColor(COL_TEXT_DIM);
    sprite.setCursor(barX, barY + barH + 2);
    sprite.print(minsLeft);
    sprite.print("m");
    
    return;
  }
  
  // Fond de la barre normale
  sprite.fillRoundRect(barX, barY, barW, barH, 3, COL_BG_LIGHT);
  
  // Progression (du bas vers le haut)
  int fillH = ((barH - 2) * pet.evolutionProgress) / 100;
  if (fillH > 0) {
    // Dégradé de couleur selon la progression
    uint16_t col;
    if (pet.evolutionProgress < 33) col = COL_WARNING;
    else if (pet.evolutionProgress < 66) col = COL_PLAY;
    else col = COL_HAPPY;
    
    sprite.fillRoundRect(barX + 1, barY + barH - 1 - fillH, barW - 2, fillH, 2, col);
  }
  
  // Petite étoile en haut si proche de l'évolution
  // Indicateur évolutions restantes aujourd'hui (petits points)
  // Si stade final, afficher une étoile
  if (pet.stage >= STAGE_ADULT_CIRCLE) {
    sprite.fillCircle(barX + 4, barY + barH/2, 8, COL_PLAY);
    for (int i = 0; i < 5; i++) {
      float angle = (i * 72 - 90 + animFrame * 5) * PI / 180.0;
      float angle2 = ((i + 2) * 72 - 90 + animFrame * 5) * PI / 180.0;
      sprite.drawLine(barX + 4 + cos(angle) * 6, barY + barH/2 + sin(angle) * 6,
                      barX + 4 + cos(angle2) * 6, barY + barH/2 + sin(angle2) * 6, COL_TEXT);
    }
  }
}

// Dessiner le menu avec icônes
void drawMenu() {
  int menuY = SCREEN_HEIGHT - 28;
  int iconSize = 20;
  int menuStartX = 28;  // Après les slots d'accessoires
  int menuEndX = SCREEN_WIDTH - 18;  // Avant la barre d'évolution
  int menuWidth = menuEndX - menuStartX;
  int spacing = (menuWidth - MENU_COUNT * iconSize) / (MENU_COUNT + 1);
  
  for (int i = 0; i < MENU_COUNT; i++) {
    int ix = menuStartX + spacing + i * (iconSize + spacing);
    bool selected = (i == selectedMenu);
    
    // Vérifier si l'action est disponible
    bool available = true;
    if (pet.stage == STAGE_EGG && i != MENU_LOVE) {
      available = false;
    }
    
    // Fond de sélection (seulement si disponible)
    if (selected && available) {
      sprite.fillRoundRect(ix - 2, menuY - 2, iconSize + 4, iconSize + 4, 4, COL_BG_LIGHT);
      sprite.drawRoundRect(ix - 2, menuY - 2, iconSize + 4, iconSize + 4, 4, COL_ACCENT);
    } else if (selected && !available) {
      sprite.drawRoundRect(ix - 2, menuY - 2, iconSize + 4, iconSize + 4, 4, COL_TEXT_DIM);
    }
    
    // Dessiner l'icône appropriée
    bool iconSelected = selected && available;
    switch (i) {
      case MENU_FEED:
        drawLeafIcon(ix, menuY, iconSize, iconSelected && available);
        break;
      case MENU_PLAY:
        drawDiceIcon(ix, menuY, iconSize, iconSelected && available);
        break;
      case MENU_CLEAN:
        drawDropIcon(ix, menuY, iconSize, iconSelected && available);
        break;
      case MENU_LOVE:
        drawHeartIcon(ix, menuY, iconSize, iconSelected);
        break;
      case MENU_MEET:
        drawMeetIcon(ix, menuY, iconSize, iconSelected && available);
        break;
    }
    
    // Cadenas sur les icônes non disponibles
    if (!available) {
      sprite.fillRoundRect(ix + iconSize - 7, menuY + iconSize - 7, 7, 7, 2, COL_BG);
      sprite.drawRoundRect(ix + iconSize - 7, menuY + iconSize - 7, 7, 7, 2, COL_TEXT_DIM);
      sprite.drawRoundRect(ix + iconSize - 5, menuY + iconSize - 10, 3, 4, 1, COL_TEXT_DIM);
    }
  }
}

// ============== DESSIN DU PERSONNAGE ==============

uint16_t getPixelColor(char c) {
  switch (c) {
    case '#': return TFT_DARKGREY;
    case 'O': return TFT_WHITE;
    case 'o': return 0xFFDF;
    case '@': return TFT_BLACK;
    case '^': return TFT_MAGENTA;
    case 'm': return TFT_PINK;
    case 'w': case 'W': return TFT_RED;
    case '-': return TFT_DARKGREY;
    default: return 0;
  }
}

void drawSpriteChar(const char** spriteData, int lines, int x, int y, int scale) {
  for (int row = 0; row < lines; row++) {
    const char* line = spriteData[row];
    int len = strlen(line);
    for (int col = 0; col < len; col++) {
      char c = line[col];
      if (c != '.') {
        uint16_t color = getPixelColor(c);
        if (scale == 1) {
          sprite.drawPixel(x + col, y + row, color);
        } else {
          sprite.fillRect(x + col * scale, y + row * scale, scale, scale, color);
        }
      }
    }
  }
}

// Sprites du personnage
const char* spriteEgg[] = {
  "........########........",
  "......##OOOOOOOO##......",
  ".....#OOOOooooOOOO#.....",
  "....#OOOooooooooOOO#....",
  "...#OOOooooooooooOOO#...",
  "...#OOooooooooooooOO#...",
  "..#OOOooooooooooooOOO#..",
  "..#OOOooooooooooooOOO#..",
  "..#OOOooooooooooooOOO#..",
  "..#OOOooooooooooooOOO#..",
  "..#OOOOooooooooooOOOO#..",
  "...#OOOOooooooooOOOO#...",
  "...#OOOOOooooooOOOOO#...",
  "....#OOOOOOOOOOOOOO#....",
  ".....##OOOOOOOOOO##.....",
  "........########........"
};

const char* spriteBaby[][16] = {
  {
    "......########......",
    "....##OOOoooOO##....",
    "...#OOOooooooOOO#...",
    "..#OOOooooooooOOO#..",
    "..#OO@@oooo@@ooO#...",
    "..#OO@@oooo@@ooO#...",
    ".#OOOooooooooooOO#..",
    ".#OO^^oooooo^^oOO#..",
    ".#OOOooowwwoooOOO#..",
    "..#OOOooooooooOO#...",
    "..#OOOOooooooOOO#...",
    "...#OOOOOOOOOOOO#...",
    "....##OOOOOOOO##....",
    "......########......",
    "....................",
    "...................."
  },
  {
    "......########......",
    "....##OOOoooOO##....",
    "...#OOOooooooOOO#...",
    "..#OOOooooooooOOO#..",
    "..#OO--oooo--ooO#...",
    "..#OOooooooooooO#...",
    ".#OOOooooooooooOO#..",
    ".#OO^^oooooo^^oOO#..",
    ".#OOOooowwwoooOOO#..",
    "..#OOOooooooooOO#...",
    "..#OOOOooooooOOO#...",
    "...#OOOOOOOOOOOO#...",
    "....##OOOOOOOO##....",
    "......########......",
    "....................",
    "...................."
  }
};

const char* spriteChild[][20] = {
  {
    ".....#########.....",
    "...##OOOoooOOO##...",
    "..#OOOooooooooOO#..",
    ".#OOOoooooooooOOO#.",
    ".#OO@@ooooo@@ooOO#.",
    ".#OO@@ooooo@@ooOO#.",
    "#OOOooooooooooooOO#",
    "#OO^^ooooooo^^ooOO#",
    "#OOOoooowwooooooOO#",
    "#OOOOooooooooooOOO#",
    ".#OOOOOooooooOOOO#.",
    "..#OOOOOOOOOOOOOO#.",
    "...##..####..##....",
    "...#O..#..#..O#....",
    "...##..#..#..##....",
    "....................",
    "....................",
    "....................",
    "....................",
    "...................."
  },
  {
    "....................",
    ".....#########.....",
    "...##OOOoooOOO##...",
    "..#OOOooooooooOO#..",
    ".#OOOoooooooooOOO#.",
    ".#OO@@ooooo@@ooOO#.",
    ".#OO@@ooooo@@ooOO#.",
    "#OOOooooooooooooOO#",
    "#OO^^ooooooo^^ooOO#",
    "#OOOoooowwooooooOO#",
    "#OOOOooooooooooOOO#",
    ".#OOOOOooooooOOOO#.",
    "..#OOOOOOOOOOOOOO#.",
    "....##..##..##.....",
    "....#O..OO..O#.....",
    "....##..##..##.....",
    "....................",
    "....................",
    "....................",
    "...................."
  }
};

const char* spriteTeen[][22] = {
  {
    "......###########......",
    "....##OOOOoooOOOO##....",
    "...#OOOOooooooooOOO#...",
    "..#OOOOoooooooooOOOO#..",
    "..#OO@@@oooo@@@oooOO#..",
    "..#OO@@@oooo@@@oooOO#..",
    "..#OOOooooooooooooOO#..",
    "..#OO^^oooooooo^^oOO#..",
    "..#OOOOoooWWoooooOOO#..",
    "...#OOOOOooooooOOOO#...",
    "##..#OOOOOOOOOOOOOO#.##",
    "#O#.#OO#OOOOOO#OOO#.#O#",
    "#O#.#OO#OOOOOO#OOO#.#O#",
    "##...###......###...##.",
    ".....#OO#....#OO#......",
    ".....#OO#....#OO#......",
    ".....####....####......",
    ".......................",
    ".......................",
    ".......................",
    ".......................",
    "......................."
  },
  {
    ".......................",
    "......###########......",
    "....##OOOOoooOOOO##....",
    "...#OOOOooooooooOOO#...",
    "..#OOOOoooooooooOOOO#..",
    "..#OO---oooo---oooOO#..",
    "..#OOOooooooooooooOO#..",
    "..#OO^^oooooooo^^oOO#..",
    "..#OOOOoooWWoooooOOO#..",
    "...#OOOOOooooooOOOO#...",
    ".##.#OOOOOOOOOOOOOO#.##",
    "#O#.#OO#OOOOOO#OOO#.#O#",
    ".##..##........##...##.",
    ".....#OO#....#OO#......",
    ".....#OO#....#OO#......",
    ".....####....####......",
    ".......................",
    ".......................",
    ".......................",
    ".......................",
    ".......................",
    "......................."
  }
};

const char* spriteAdult[][24] = {
  {
    "......#############........",
    "....##OOOOOoooOOOOO##......",
    "...#OOOOOooooooooOOOO#.....",
    "..#OOOOOOoooooooooOOOO#....",
    "..#OOO@@@@oo@@@@oooOOO#....",
    "..#OOO@@@@oo@@@@oooOOO#....",
    "..#OOOOoooooooooooooOO#....",
    "..#OOO^^oooooooo^^oOOO#....",
    "..#OOOOOooWWWWooooOOOO#....",
    "...#OOOOOOooooooOOOOO#.....",
    "....#OOOOOOOOOOOOOOO#......",
    "....#OOO#OOOOOO#OOOO#......",
    "....#OOO#OOOOOO#OOOO#.##...",
    ".....#OO#OOOOOO#OOO#.#O#...",
    ".....####......####..#OO#..",
    ".....#OOO#....#OOO#...##...",
    ".....#OOO#....#OOO#........",
    ".....#####....#####........",
    "...........................",
    "...........................",
    "...........................",
    "...........................",
    "...........................",
    "..........................."
  },
  {
    "...........................",
    "......#############........",
    "....##OOOOOoooOOOOO##......",
    "...#OOOOOooooooooOOOO#.....",
    "..#OOOOOOoooooooooOOOO#....",
    "..#OOO----oo----oooOOO#....",
    "..#OOOOoooooooooooooOO#....",
    "..#OOO^^oooooooo^^oOOO#....",
    "..#OOOOOooWWWWooooOOOO#....",
    "...#OOOOOOooooooOOOOO#.....",
    "....#OOOOOOOOOOOOOOO#......",
    "....#OOO#OOOOOO#OOOO#......",
    ".....##..........##...##...",
    ".....#OOO#....#OOO#..#O#...",
    ".....#OOO#....#OOO#..#OO#..",
    ".....#####....#####...##...",
    "...........................",
    "...........................",
    "...........................",
    "...........................",
    "...........................",
    "...........................",
    "...........................",
    "..........................."
  }
};

const char* spriteSleeping[] = {
  "......########......",
  "....##OOOOOOOO##....",
  "...#OOOooooooOOO#...",
  "..#OOOooooooooOOO#..",
  "..#OO--oooo--ooO#...",
  "..#OOooooooooooO#...",
  ".#OOOooooooooooOO#..",
  ".#OO^^oooooo^^oOO#..",
  ".#OOOooooooooOOO#...",
  "..#OOOooooooooOO#...",
  "..#OOOOooooooOOO#...",
  "...#OOOOOOOOOOOO#...",
  "....##OOOOOOOO##....",
  "......########......",
  "....................",
  "...................."
};

// Obtenir le sprite de base et le type d'accessoire pour un stade donne
void getStageInfo(PetStage stage, int* baseSprite, int* accessory) {
  // baseSprite: 0=egg, 1=baby, 2=child, 3=teen, 4=adult
  // accessory: 0=none, 1=carre bleu, 2=triangle rouge, 3=rond jaune
  
  if (stage == STAGE_EGG) {
    *baseSprite = 0;
    *accessory = 0;
  }
  else if (stage >= STAGE_BABY && stage <= STAGE_BABY_CIRCLE) {
    *baseSprite = 1;
    *accessory = stage - STAGE_BABY;
  }
  else if (stage >= STAGE_CHILD && stage <= STAGE_CHILD_CIRCLE) {
    *baseSprite = 2;
    *accessory = stage - STAGE_CHILD;
  }
  else if (stage >= STAGE_TEEN && stage <= STAGE_TEEN_CIRCLE) {
    *baseSprite = 3;
    *accessory = stage - STAGE_TEEN;
  }
  else if (stage >= STAGE_ADULT && stage <= STAGE_ADULT_CIRCLE) {
    *baseSprite = 4;
    *accessory = stage - STAGE_ADULT;
  }
  else {
    *baseSprite = 4;
    *accessory = 3;
  }
}

void drawPet(int centerX, int centerY, bool sleeping) {
  int frame = animFrame % 2;
  int scale = 3;
  int offsetX, offsetY;
  
  if (sleeping) {
    offsetX = centerX - 10 * scale;
    offsetY = centerY - 8 * scale;
    drawSpriteChar(spriteSleeping, 16, offsetX, offsetY, scale);
    return;
  }
  
  int baseSprite, accessory;
  getStageInfo(pet.stage, &baseSprite, &accessory);
  
  // Points decoratifs autour du personnage si accessoire debloque
  if (accessory > 0) {
    // Couleurs: carre bleu, triangle rouge, rond jaune
    uint16_t accessoryColors[] = {0x001F, COL_DANGER, COL_PLAY};
    uint16_t dotColor = accessoryColors[accessory - 1];
    
    for (int i = 0; i < 6; i++) {
      float angle = (i * 60 + animFrame * 3) * PI / 180.0;
      int radius = 38 + (animFrame % 4);
      int dx = centerX + cos(angle) * radius;
      int dy = centerY - 5 + sin(angle) * radius;
      int dotSize = (i % 2 == 0) ? 2 : 1;
      sprite.fillCircle(dx, dy, dotSize, dotColor);
    }
  }
  
  // Dessiner le sprite de base (sans accessoires)
  switch (baseSprite) {
    case 0:  // Oeuf
      offsetX = centerX - 12 * scale;
      offsetY = centerY - 8 * scale;
      if (frame == 1) offsetX += random(-1, 2);
      drawSpriteChar(spriteEgg, 16, offsetX, offsetY, scale);
      break;
      
    case 1:  // Bebe
      offsetX = centerX - 10 * scale;
      offsetY = centerY - 8 * scale;
      drawSpriteChar(spriteBaby[frame], 16, offsetX, offsetY, scale);
      break;
      
    case 2:  // Enfant
      offsetX = centerX - 10 * scale;
      offsetY = centerY - 10 * scale;
      drawSpriteChar(spriteChild[frame], 20, offsetX, offsetY, scale);
      break;
      
    case 3:  // Ado (avec bras - sprite plus large)
      offsetX = centerX - 12 * scale;
      offsetY = centerY - 11 * scale;
      drawSpriteChar(spriteTeen[frame], 22, offsetX, offsetY, scale);
      break;
      
    case 4:  // Adulte (avec queue - sprite plus large)
    default:
      offsetX = centerX - 14 * scale;
      offsetY = centerY - 12 * scale;
      drawSpriteChar(spriteAdult[frame], 24, offsetX, offsetY, scale);
      break;
  }
  // Les accessoires sont maintenant affiches dans les cases a gauche
}

// Dessiner les cases d'accessoires a gauche de l'ecran
void drawAccessorySlots() {
  int slotX = 5;
  int slotY = 25;
  int slotSize = 18;
  int slotSpacing = 5;
  
  int baseSprite, currentAccessory;
  getStageInfo(pet.stage, &baseSprite, &currentAccessory);
  
  // 3 slots: carre bleu, triangle rouge, rond jaune
  uint16_t accessoryColors[] = {0x001F, COL_DANGER, COL_PLAY};
  
  for (int i = 0; i < 3; i++) {
    int y = slotY + i * (slotSize + slotSpacing);
    bool unlocked = (i + 1) <= currentAccessory;
    
    // Fond du slot
    if (unlocked) {
      // Slot debloque : fond colore
      sprite.fillRoundRect(slotX, y, slotSize, slotSize, 3, accessoryColors[i]);
      sprite.drawRoundRect(slotX, y, slotSize, slotSize, 3, COL_TEXT);
    } else {
      // Slot verrouille : fond gris avec cadenas
      sprite.fillRoundRect(slotX, y, slotSize, slotSize, 3, COL_BG_LIGHT);
      sprite.drawRoundRect(slotX, y, slotSize, slotSize, 3, COL_TEXT_DIM);
      
      // Petit cadenas
      int lx = slotX + slotSize/2;
      int ly = y + slotSize/2;
      sprite.drawRoundRect(lx - 3, ly - 1, 6, 5, 1, COL_TEXT_DIM);
      sprite.drawRoundRect(lx - 2, ly - 4, 4, 4, 1, COL_TEXT_DIM);
    }
    
    // Dessiner l'icone de l'accessoire dans le slot
    if (unlocked) {
      int cx = slotX + slotSize/2;
      int cy = y + slotSize/2;
      
      switch (i) {
        case 0:  // Carre bleu
          sprite.fillRect(cx - 4, cy - 4, 8, 8, COL_TEXT);
          break;
          
        case 1:  // Triangle rouge
          sprite.fillTriangle(cx, cy - 5, cx - 5, cy + 4, cx + 5, cy + 4, COL_TEXT);
          break;
          
        case 2:  // Rond jaune
          sprite.fillCircle(cx, cy, 5, COL_TEXT);
          break;
      }
    }
  }
  
  // Indicateur de forme de base (petit personnage simplifie)
  int formY = slotY + 3 * (slotSize + slotSpacing) + 3;
  
  // Icone de la forme
  int fx = slotX + slotSize/2;
  int fy = formY + 6;
  
  switch (baseSprite) {
    case 0:  // Oeuf
      sprite.fillEllipse(fx, fy, 5, 6, COL_TEXT_DIM);
      break;
    case 1:  // Bebe
      sprite.fillCircle(fx, fy, 4, COL_TEXT_DIM);
      break;
    case 2:  // Enfant
      sprite.fillCircle(fx, fy - 1, 4, COL_TEXT_DIM);
      sprite.fillRect(fx - 2, fy + 3, 4, 3, COL_TEXT_DIM);
      break;
    case 3:  // Ado (avec bras)
      sprite.fillCircle(fx, fy - 2, 4, COL_TEXT_DIM);
      sprite.fillRect(fx - 3, fy + 2, 6, 5, COL_TEXT_DIM);
      sprite.fillRect(fx - 6, fy + 3, 3, 2, COL_TEXT_DIM);  // bras gauche
      sprite.fillRect(fx + 3, fy + 3, 3, 2, COL_TEXT_DIM);  // bras droit
      break;
    case 4:  // Adulte (avec queue)
      sprite.fillCircle(fx, fy - 3, 5, COL_TEXT_DIM);
      sprite.fillRect(fx - 4, fy + 2, 8, 6, COL_TEXT_DIM);
      sprite.fillCircle(fx + 6, fy + 6, 2, COL_TEXT_DIM);  // queue
      break;
  }
}

// Dessiner les Z du sommeil
void drawSleepingZ(int baseX, int baseY, int frame) {
  int zSizes[] = {8, 12, 16};
  int zOffsets[] = {0, -15, -32};
  
  for (int i = 0; i < 3; i++) {
    int animOffset = ((frame + i * 3) % 12);
    if (animOffset < 8) {
      int zx = baseX + 20 + i * 12;
      int zy = baseY + zOffsets[i] - animOffset;
      int zSize = zSizes[i];
      uint8_t alpha = 255 - animOffset * 25;
      uint16_t col = sprite.color565(alpha * 100 / 255, alpha * 200 / 255, alpha);
      
      // Dessiner un Z
      sprite.drawLine(zx, zy, zx + zSize, zy, col);
      sprite.drawLine(zx + zSize, zy, zx, zy + zSize, col);
      sprite.drawLine(zx, zy + zSize, zx + zSize, zy + zSize, col);
    }
  }
}

// Barre de stats miniature avec icône
void drawMiniStatBar(int x, int y, int w, int value, uint16_t color) {
  // Fond
  sprite.fillRoundRect(x, y, w, 5, 2, COL_BG_LIGHT);
  // Valeur
  int barW = (w - 2) * value / 100;
  if (barW > 0) {
    sprite.fillRoundRect(x + 1, y + 1, barW, 3, 1, color);
  }
}

void drawMiniStats() {
  int y = 3;
  int barW = 28;
  int iconSize = 8;
  int spacing = 2;
  int x = 3;
  
  // Faim (feuille)
  sprite.fillCircle(x + 3, y + 3, 3, COL_FOOD);
  drawMiniStatBar(x + iconSize, y, barW, pet.hunger, COL_FOOD);
  x += iconSize + barW + spacing;
  
  // Bonheur (dé simplifié)
  sprite.fillRect(x, y, 6, 6, COL_PLAY);
  sprite.drawPixel(x + 3, y + 3, COL_BG);
  drawMiniStatBar(x + iconSize, y, barW, pet.happiness, COL_PLAY);
  x += iconSize + barW + spacing;
  
  // Propreté (goutte)
  sprite.fillCircle(x + 3, y + 4, 3, COL_CLEAN);
  sprite.fillTriangle(x + 3, y, x, y + 4, x + 6, y + 4, COL_CLEAN);
  drawMiniStatBar(x + iconSize, y, barW, pet.cleanliness, COL_CLEAN);
  x += iconSize + barW + spacing;
  
  // Amour (cœur)
  sprite.fillCircle(x + 2, y + 2, 2, COL_LOVE);
  sprite.fillCircle(x + 5, y + 2, 2, COL_LOVE);
  sprite.fillTriangle(x, y + 3, x + 7, y + 3, x + 3, y + 7, COL_LOVE);
  drawMiniStatBar(x + iconSize, y, barW, min(100, (int)pet.love), COL_LOVE);
  
  // Heure a droite (si disponible)
  if (getLocalTime(&timeInfo)) {
    char timeStr[6];
    sprintf(timeStr, "%02d:%02d", timeInfo.tm_hour, timeInfo.tm_min);
    sprite.setTextColor(COL_TEXT_DIM);
    sprite.setTextSize(1);
    sprite.setCursor(SCREEN_WIDTH - 58, y + 1);
    sprite.print(timeStr);
  }
  
  // Batterie tout a droite
  drawBatteryIcon(SCREEN_WIDTH - 22, y - 1, batteryPercent);
}

// ============== ÉCRANS ==============

void drawMainScreen() {
  sprite.fillSprite(COL_BG);
  
  // Stats en haut
  drawMiniStats();
  
  // Slots d'accessoires à gauche
  drawAccessorySlots();
  
  // Barre d'évolution à droite
  drawEvolutionBar();
  
  // Personnage au centre (entre les deux barres latérales)
  int petX = SCREEN_WIDTH / 2;
  int petY = SCREEN_HEIGHT / 2 - 15;
  drawPet(petX, petY, false);
  
  // Menu en bas
  drawMenu();
  
  sprite.pushSprite(0, 0);
}

void drawSleepScreen() {
  sprite.fillSprite(COL_SLEEP);
  
  // Etoiles
  for (int i = 0; i < 20; i++) {
    int sx = (i * 37 + animFrame * 2) % SCREEN_WIDTH;
    int sy = (i * 19) % (SCREEN_HEIGHT - 30);
    int brightness = ((animFrame + i) % 4 == 0) ? COL_TEXT : COL_TEXT_DIM;
    sprite.drawPixel(sx, sy, brightness);
    if ((animFrame + i) % 5 == 0) {
      sprite.drawPixel(sx + 1, sy, brightness);
      sprite.drawPixel(sx, sy + 1, brightness);
    }
  }
  
  // Lune
  sprite.fillCircle(SCREEN_WIDTH - 25, 20, 12, 0xFFE0);
  sprite.fillCircle(SCREEN_WIDTH - 20, 17, 10, COL_SLEEP);
  
  // Batterie en haut a gauche
  drawBatteryIcon(5, 3, batteryPercent);
  
  // Personnage endormi
  int petX = SCREEN_WIDTH / 2;
  int petY = SCREEN_HEIGHT / 2;
  drawPet(petX, petY, true);
  
  // Z animes
  drawSleepingZ(petX + 30, petY, animFrame);
  
  sprite.pushSprite(0, 0);
}

void drawActionScreen(MenuOption action) {
  sprite.fillSprite(COL_BG);
  
  int petX = SCREEN_WIDTH / 2;
  int petY = SCREEN_HEIGHT / 2 - 10;
  drawPet(petX, petY, false);
  
  // Particules selon l'action
  switch (action) {
    case MENU_FEED:
      for (int i = 0; i < 6; i++) {
        int px = petX - 40 + random(80);
        int py = petY - 30 + random(40);
        // Mini feuilles
        sprite.fillEllipse(px, py, 4, 3, COL_FOOD);
      }
      break;
      
    case MENU_PLAY:
      for (int i = 0; i < 8; i++) {
        int px = petX - 50 + random(100);
        int py = 20 + random(50);
        // Étoiles
        sprite.drawLine(px - 4, py, px + 4, py, COL_PLAY);
        sprite.drawLine(px, py - 4, px, py + 4, COL_PLAY);
        sprite.drawLine(px - 2, py - 2, px + 2, py + 2, COL_PLAY);
        sprite.drawLine(px + 2, py - 2, px - 2, py + 2, COL_PLAY);
      }
      break;
      
    case MENU_CLEAN:
      for (int i = 0; i < 10; i++) {
        int px = petX - 40 + random(80);
        int py = petY - 30 + random(60);
        int r = 3 + random(5);
        sprite.drawCircle(px, py, r, COL_CLEAN);
        sprite.drawCircle(px, py, r - 1, 0xAFFF);
      }
      break;
      
    case MENU_LOVE:
      for (int i = 0; i < 7; i++) {
        int px = petX - 35 + random(70);
        int py = 15 + random(40);
        // Cœurs
        sprite.fillCircle(px - 3, py, 4, COL_LOVE);
        sprite.fillCircle(px + 3, py, 4, COL_LOVE);
        sprite.fillTriangle(px - 7, py + 2, px + 7, py + 2, px, py + 10, COL_LOVE);
      }
      break;
      
    default:
      break;
  }
  
  sprite.pushSprite(0, 0);
}

void drawMeetScreen() {
  sprite.fillSprite(COL_BG);
  
  if (!espNowReady) {
    // Icône d'erreur
    sprite.fillCircle(SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2, 20, COL_DANGER);
    sprite.drawLine(SCREEN_WIDTH / 2 - 8, SCREEN_HEIGHT / 2 - 8, 
                    SCREEN_WIDTH / 2 + 8, SCREEN_HEIGHT / 2 + 8, COL_TEXT);
    sprite.drawLine(SCREEN_WIDTH / 2 + 8, SCREEN_HEIGHT / 2 - 8, 
                    SCREEN_WIDTH / 2 - 8, SCREEN_HEIGHT / 2 + 8, COL_TEXT);
  } else if (petReceived) {
    // Ami trouvé ! Deux personnages avec cœur
    int leftX = SCREEN_WIDTH / 3;
    int rightX = 2 * SCREEN_WIDTH / 3;
    int y = SCREEN_HEIGHT / 2;
    
    drawPet(leftX, y, false);
    
    // Dessiner l'ami (simplifié)
    sprite.fillCircle(rightX, y, 20, 0xFFDF);
    sprite.fillCircle(rightX - 6, y - 5, 4, TFT_BLACK);
    sprite.fillCircle(rightX + 6, y - 5, 4, TFT_BLACK);
    sprite.fillCircle(rightX - 4, y + 3, 3, TFT_MAGENTA);
    sprite.fillCircle(rightX + 4, y + 3, 3, TFT_MAGENTA);
    
    // Cœurs centraux animés
    int hx = SCREEN_WIDTH / 2;
    int hy = 25;
    for (int s = 0; s < 3; s++) {
      int offset = (animFrame + s * 2) % 10;
      int size = 8 + s * 3;
      sprite.fillCircle(hx - size/3, hy - offset, size/2, COL_LOVE);
      sprite.fillCircle(hx + size/3, hy - offset, size/2, COL_LOVE);
      sprite.fillTriangle(hx - size/2 - 2, hy - offset, hx + size/2 + 2, hy - offset, 
                          hx, hy + size - offset, COL_LOVE);
    }
    
  } else {
    // Recherche en cours - ondes
    int cx = SCREEN_WIDTH / 2;
    int cy = SCREEN_HEIGHT / 2;
    
    // Deux têtes au centre
    drawMeetIcon(cx - 15, cy - 15, 30, true);
    
    // Ondes circulaires
    for (int i = 0; i < 4; i++) {
      int r = 25 + i * 15 + (animFrame % 15);
      uint8_t alpha = 200 - i * 40 - (animFrame % 15) * 3;
      if (alpha > 20) {
        uint16_t col = sprite.color565(0, alpha, alpha);
        sprite.drawCircle(cx, cy, r, col);
      }
    }
    
    // Envoyer signal
    if (animFrame % 8 == 0) {
      broadcastPet();
    }
  }
  
  sprite.pushSprite(0, 0);
}

void drawEvolveScreen() {
  sprite.fillSprite(COL_BG);
  
  // Effet de lumière rayonnante
  int cx = SCREEN_WIDTH / 2;
  int cy = SCREEN_HEIGHT / 2 - 10;
  
  for (int i = 0; i < 12; i++) {
    float angle = (i * 30 + animFrame * 10) * PI / 180.0;
    int len = 40 + (animFrame % 3) * 5;
    int x1 = cx + cos(angle) * 20;
    int y1 = cy + sin(angle) * 20;
    int x2 = cx + cos(angle) * len;
    int y2 = cy + sin(angle) * len;
    uint16_t col = sprite.color565(255, 255, 100);
    sprite.drawLine(x1, y1, x2, y2, col);
  }
  
  // Cercles de lumière
  for (int r = 50; r > 20; r -= 8) {
    uint16_t col = sprite.color565(255 - (50-r)*4, 255 - (50-r)*4, 50);
    sprite.drawCircle(cx, cy, r + (animFrame % 5), col);
  }
  
  // Personnage
  drawPet(cx, cy, false);
  
  // Étoiles qui montent
  for (int i = 0; i < 6; i++) {
    int sx = cx - 50 + (i * 20);
    int sy = SCREEN_HEIGHT - ((animFrame * 3 + i * 10) % 80);
    sprite.drawLine(sx - 3, sy, sx + 3, sy, COL_PLAY);
    sprite.drawLine(sx, sy - 3, sx, sy + 3, COL_PLAY);
  }
  
  sprite.pushSprite(0, 0);
}

// Animation de deep sleep avec Z et lumière qui s'éteint
void drawDeepSleepAnimation() {
  // Calculer la luminosité qui diminue
  int brightness = max(0, 255 - deepSleepFrame * 6);
  
  // Phase 1: Le personnage s'endort avec des Z (frames 0-25)
  if (deepSleepFrame < 25) {
    uint16_t bgColor = sprite.color565(brightness / 30, brightness / 35, brightness / 25);
    sprite.fillSprite(bgColor);
    
    int petX = SCREEN_WIDTH / 2;
    int petY = SCREEN_HEIGHT / 2;
    
    // Personnage endormi
    drawPet(petX, petY, true);
    
    // Z qui sortent et montent
    for (int i = 0; i < 4; i++) {
      int zFrame = deepSleepFrame - i * 4;
      if (zFrame > 0 && zFrame < 20) {
        int zx = petX + 35 + i * 10;
        int zy = petY - 15 - zFrame * 2;
        int zSize = 6 + i * 3;
        
        uint8_t zAlpha = min(255, 255 - zFrame * 10);
        uint16_t zCol = sprite.color565(zAlpha * 80 / 255, zAlpha * 180 / 255, zAlpha);
        
        // Dessiner Z stylisé
        sprite.drawLine(zx, zy, zx + zSize, zy, zCol);
        sprite.drawLine(zx + zSize, zy, zx, zy + zSize, zCol);
        sprite.drawLine(zx, zy + zSize, zx + zSize, zy + zSize, zCol);
      }
    }
  }
  // Phase 2: Effet TV qui s'éteint (frames 25-50)
  else {
    sprite.fillSprite(COL_BG);
    
    int phase2Frame = deepSleepFrame - 25;
    
    // L'image se compresse verticalement puis horizontalement
    if (phase2Frame < 15) {
      // Compression verticale - bande horizontale qui rétrécit
      int bandHeight = max(2, SCREEN_HEIGHT / 2 - phase2Frame * 5);
      int bandY = SCREEN_HEIGHT / 2 - bandHeight / 2;
      
      // Fond lumineux de la bande
      uint8_t lumBand = 200 - phase2Frame * 10;
      uint16_t bandCol = sprite.color565(lumBand, lumBand, lumBand);
      sprite.fillRect(0, bandY, SCREEN_WIDTH, bandHeight, bandCol);
      
    } else {
      // Compression horizontale - point qui disparaît
      int pointPhase = phase2Frame - 15;
      int pointWidth = max(0, 80 - pointPhase * 8);
      
      if (pointWidth > 0) {
        int pointX = SCREEN_WIDTH / 2 - pointWidth / 2;
        uint8_t lumPoint = max(0, 255 - pointPhase * 20);
        uint16_t pointCol = sprite.color565(lumPoint, lumPoint, lumPoint);
        sprite.fillRect(pointX, SCREEN_HEIGHT / 2 - 1, pointWidth, 3, pointCol);
        
        // Petit flash au centre
        if (pointWidth < 20) {
          sprite.fillCircle(SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2, max(1, pointWidth / 4), COL_TEXT);
        }
      }
    }
  }
  
  sprite.pushSprite(0, 0);
  deepSleepFrame++;
}

// ============== MINI-JEUX ==============

void initMiniGame() {
  // Choisir un jeu aléatoire
  currentGame = (MiniGameType)random(GAME_COUNT);
  gamePhase = 0;  // Phase intro
  gameScore = 0;
  gameTimer = 0;
  gameDataIndex = 0;
  gameWon = false;
  gameStartTime = millis();
  gameLastUpdate = millis();
  gameBarPos = 0;
  gameBarDir = 1;
  playerPos = SCREEN_WIDTH / 2;
  
  // Initialisation spécifique selon le jeu
  switch (currentGame) {
    case GAME_CATCH_STAR:
      // 5 étoiles à attraper
      gameTarget = 5;
      gameData[0] = -1;  // Pas d'étoile active
      break;
      
    case GAME_STOP_BAR:
      // Arrêter 3 fois dans la zone verte
      gameTarget = 3;
      gameBarPos = 0;
      break;
      
    case GAME_SIMON:
      // Séquence de 4 éléments
      gameTarget = 4;
      for (int i = 0; i < 4; i++) {
        gameData[i] = random(2);  // 0 = jaune (gauche), 1 = vert (droite)
      }
      gameDataIndex = 0;
      break;
      
    case GAME_TAP_HEART:
      // Taper 5 cœurs au bon moment
      gameTarget = 5;
      heartSide = -1;  // Pas de cœur actif
      heartTime = 0;
      break;
      
    case GAME_CATCH:
      // Attraper 5 cadeaux
      gameTarget = 5;
      playerPos = SCREEN_WIDTH / 2;
      for (int i = 0; i < 5; i++) {
        giftX[i] = -100;  // Hors écran
        giftY[i] = 0;
        giftActive[i] = 0;
      }
      break;
  }
}

void drawMiniGameIntro() {
  sprite.fillSprite(COL_BG);
  
  int cx = SCREEN_WIDTH / 2;
  int cy = SCREEN_HEIGHT / 2;
  
  // Dessiner l'icône du jeu
  switch (currentGame) {
    case GAME_CATCH_STAR:
      // Étoile avec zones jaune/vert
      for (int i = 0; i < 5; i++) {
        float angle = (i * 72 - 90) * PI / 180.0;
        float angle2 = ((i + 2) * 72 - 90) * PI / 180.0;
        sprite.drawLine(cx + cos(angle) * 30, cy + sin(angle) * 30,
                        cx + cos(angle2) * 30, cy + sin(angle2) * 30, COL_PLAY);
      }
      // Indicateurs boutons
      sprite.fillCircle(cx - 50, cy + 30, 8, COL_PLAY);  // Jaune gauche
      sprite.fillCircle(cx + 50, cy + 30, 8, COL_HAPPY); // Vert droite
      break;
      
    case GAME_STOP_BAR:
      // Barre avec zone verte
      sprite.fillRect(cx - 50, cy - 5, 100, 10, COL_TEXT_DIM);
      sprite.fillRect(cx - 10, cy - 5, 20, 10, COL_HAPPY);
      sprite.fillRect(cx - 2, cy - 8, 4, 16, COL_DANGER);
      break;
      
    case GAME_SIMON:
      // Deux cercles jaune et vert
      sprite.fillCircle(cx - 30, cy, 25, COL_PLAY);   // Jaune
      sprite.fillCircle(cx + 30, cy, 25, COL_HAPPY);  // Vert
      break;
      
    case GAME_TAP_HEART:
      // Cœur au centre avec zones jaune/vert
      sprite.fillCircle(cx - 8, cy - 5, 12, COL_LOVE);
      sprite.fillCircle(cx + 8, cy - 5, 12, COL_LOVE);
      sprite.fillTriangle(cx - 20, cy, cx + 20, cy, cx, cy + 20, COL_LOVE);
      // Indicateurs boutons
      sprite.fillCircle(cx - 50, cy + 30, 8, COL_PLAY);  // Jaune gauche
      sprite.fillCircle(cx + 50, cy + 30, 8, COL_HAPPY); // Vert droite
      break;
      
    case GAME_CATCH:
      // Personnage en bas et cadeaux qui tombent
      sprite.fillCircle(cx, cy + 25, 12, COL_TEXT);
      // Cadeaux (petits carrés colorés)
      sprite.fillRoundRect(cx - 40, cy - 25, 16, 16, 3, COL_LOVE);
      sprite.fillRoundRect(cx + 25, cy - 15, 16, 16, 3, COL_PLAY);
      sprite.fillRoundRect(cx - 10, cy - 35, 16, 16, 3, COL_HAPPY);
      // Flèches jaune/vert
      sprite.fillTriangle(30, cy + 40, 45, cy + 32, 45, cy + 48, COL_PLAY);
      sprite.fillTriangle(SCREEN_WIDTH - 30, cy + 40, SCREEN_WIDTH - 45, cy + 32, SCREEN_WIDTH - 45, cy + 48, COL_HAPPY);
      break;
  }
  
  sprite.pushSprite(0, 0);
}

void drawGameCatchStar() {
  sprite.fillSprite(COL_BG);
  
  // Score en haut
  for (int i = 0; i < gameTarget; i++) {
    uint16_t col = (i < gameScore) ? COL_PLAY : COL_BG_LIGHT;
    sprite.fillCircle(20 + i * 20, 15, 6, col);
  }
  
  // Zone gauche (jaune) et droite (vert)
  sprite.drawRoundRect(10, 40, 80, 80, 10, COL_PLAY);
  sprite.drawRoundRect(SCREEN_WIDTH - 90, 40, 80, 80, 10, COL_HAPPY);
  
  // Indicateurs boutons
  sprite.fillCircle(50, 110, 6, COL_PLAY);   // Jaune gauche
  sprite.fillCircle(SCREEN_WIDTH - 50, 110, 6, COL_HAPPY); // Vert droite
  
  // Étoile active
  if (gameData[0] >= 0) {
    int starX = (gameData[0] == 0) ? 50 : SCREEN_WIDTH - 50;
    int starY = 80;
    uint16_t starCol = (gameData[0] == 0) ? COL_PLAY : COL_HAPPY;
    
    // Dessiner étoile
    for (int i = 0; i < 5; i++) {
      float angle = (i * 72 - 90 + animFrame * 10) * PI / 180.0;
      float angle2 = ((i + 2) * 72 - 90 + animFrame * 10) * PI / 180.0;
      sprite.drawLine(starX + cos(angle) * 25, starY + sin(angle) * 25,
                      starX + cos(angle2) * 25, starY + sin(angle2) * 25, starCol);
      sprite.drawLine(starX + cos(angle) * 20, starY + sin(angle) * 20,
                      starX + cos(angle2) * 20, starY + sin(angle2) * 20, COL_TEXT);
    }
  }
  
  sprite.pushSprite(0, 0);
}

void drawGameStopBar() {
  sprite.fillSprite(COL_BG);
  
  // Score en haut
  for (int i = 0; i < gameTarget; i++) {
    uint16_t col = (i < gameScore) ? COL_HAPPY : COL_BG_LIGHT;
    sprite.fillCircle(SCREEN_WIDTH/2 - 20 + i * 20, 15, 6, col);
  }
  
  int barY = SCREEN_HEIGHT / 2;
  int barWidth = 180;
  int barX = (SCREEN_WIDTH - barWidth) / 2;
  
  // Barre de fond
  sprite.fillRoundRect(barX, barY - 8, barWidth, 16, 4, COL_BG_LIGHT);
  
  // Zone verte (cible) - au centre
  int zoneWidth = 30;
  int zoneX = barX + (barWidth - zoneWidth) / 2;
  sprite.fillRoundRect(zoneX, barY - 8, zoneWidth, 16, 4, COL_HAPPY);
  
  // Curseur mobile
  int cursorX = barX + (int)(gameBarPos * (barWidth - 8));
  sprite.fillRoundRect(cursorX, barY - 12, 8, 24, 3, COL_DANGER);
  
  // Instructions visuelles en bas
  sprite.fillRoundRect(SCREEN_WIDTH/2 - 25, SCREEN_HEIGHT - 25, 50, 20, 5, COL_TEXT_DIM);
  
  sprite.pushSprite(0, 0);
}

void drawGameSimon() {
  sprite.fillSprite(COL_BG);
  
  int cx = SCREEN_WIDTH / 2;
  int cy = SCREEN_HEIGHT / 2;
  
  // Phase d'affichage de la séquence
  if (gamePhase == 1) {
    // Montrer la séquence
    int showIndex = (millis() - gameStartTime) / 600;
    
    // Bouton jaune (gauche)
    uint16_t leftCol = COL_PLAY;
    if (showIndex < gameTarget && gameData[showIndex] == 0) {
      // Actif = plus lumineux et plus gros
      sprite.fillCircle(cx - 50, cy, 38, COL_TEXT);
      sprite.fillCircle(cx - 50, cy, 35, leftCol);
    } else {
      sprite.fillCircle(cx - 50, cy, 30, leftCol);
    }
    
    // Bouton vert (droite)
    uint16_t rightCol = COL_HAPPY;
    if (showIndex < gameTarget && gameData[showIndex] == 1) {
      // Actif = plus lumineux et plus gros
      sprite.fillCircle(cx + 50, cy, 38, COL_TEXT);
      sprite.fillCircle(cx + 50, cy, 35, rightCol);
    } else {
      sprite.fillCircle(cx + 50, cy, 30, rightCol);
    }
    
    // Progression
    for (int i = 0; i < gameTarget; i++) {
      uint16_t col = (i <= showIndex) ? COL_TEXT : COL_BG_LIGHT;
      sprite.fillCircle(cx - 30 + i * 20, 20, 4, col);
    }
    
  } else if (gamePhase == 2) {
    // Phase de réponse du joueur
    // Bouton jaune (gauche)
    sprite.fillCircle(cx - 50, cy, 30, COL_PLAY);
    sprite.drawCircle(cx - 50, cy, 32, COL_TEXT);
    
    // Bouton vert (droite)
    sprite.fillCircle(cx + 50, cy, 30, COL_HAPPY);
    sprite.drawCircle(cx + 50, cy, 32, COL_TEXT);
    
    // Progression de la réponse
    for (int i = 0; i < gameTarget; i++) {
      uint16_t col = (i < gameDataIndex) ? COL_TEXT : COL_BG_LIGHT;
      sprite.fillCircle(cx - 30 + i * 20, 20, 4, col);
    }
  }
  
  sprite.pushSprite(0, 0);
}

// Jeu TAP HEART - Un cœur apparaît à gauche ou droite, appuie sur le bon bouton !
void drawGameTapHeart() {
  sprite.fillSprite(COL_BG);
  
  // Score en haut
  for (int i = 0; i < gameTarget; i++) {
    uint16_t col = (i < gameScore) ? COL_LOVE : COL_BG_LIGHT;
    sprite.fillCircle(20 + i * 20, 15, 6, col);
  }
  
  // Zones de jeu (agrandies pour inclure les indicateurs)
  // Zone gauche (jaune)
  sprite.drawRoundRect(15, 30, 90, 85, 10, COL_PLAY);
  sprite.fillCircle(60, 100, 8, COL_PLAY);  // Indicateur bouton jaune (dans le cadre)
  
  // Zone droite (vert)
  sprite.drawRoundRect(SCREEN_WIDTH - 105, 30, 90, 85, 10, COL_HAPPY);
  sprite.fillCircle(SCREEN_WIDTH - 60, 100, 8, COL_HAPPY);  // Indicateur bouton vert (dans le cadre)
  
  // Cœur actif
  if (heartSide >= 0) {
    int hx = (heartSide == 0) ? 60 : SCREEN_WIDTH - 60;
    int hy = 62;
    
    // Effet de pulsation
    int pulse = (animFrame % 4 < 2) ? 0 : 2;
    int size = 12 + pulse;
    
    // Dessiner le cœur
    sprite.fillCircle(hx - size/2, hy - size/3, size/2 + 2, COL_LOVE);
    sprite.fillCircle(hx + size/2, hy - size/3, size/2 + 2, COL_LOVE);
    sprite.fillTriangle(hx - size - 2, hy, hx + size + 2, hy, hx, hy + size, COL_LOVE);
    
    // Timer visuel (barre qui diminue) - au-dessus de l'indicateur bouton
    unsigned long elapsed = millis() - heartTime;
    int timeLeft = 1500 - elapsed;  // 1.5 secondes pour réagir
    if (timeLeft > 0) {
      int barW = (timeLeft * 60) / 1500;
      int barX = (heartSide == 0) ? 30 : SCREEN_WIDTH - 90;
      sprite.fillRect(barX, 82, barW, 4, COL_WARNING);
    }
  }
  
  sprite.pushSprite(0, 0);
}

// Jeu CATCH - Attrape les cadeaux qui tombent !
void drawGameCatch() {
  sprite.fillSprite(COL_BG);
  
  // Score en haut
  for (int i = 0; i < gameTarget; i++) {
    uint16_t col = (i < gameScore) ? COL_HAPPY : COL_BG_LIGHT;
    sprite.fillCircle(20 + i * 20, 15, 6, col);
  }
  
  // Sol
  sprite.drawLine(0, SCREEN_HEIGHT - 18, SCREEN_WIDTH, SCREEN_HEIGHT - 18, COL_TEXT_DIM);
  
  // Joueur (le pet avec les bras tendus)
  int playerY = SCREEN_HEIGHT - 32;
  sprite.fillCircle(playerPos, playerY, 12, COL_TEXT);
  // Yeux contents
  sprite.fillCircle(playerPos - 4, playerY - 3, 2, COL_BG);
  sprite.fillCircle(playerPos + 4, playerY - 3, 2, COL_BG);
  // Joues
  sprite.fillCircle(playerPos - 6, playerY + 2, 2, COL_LOVE);
  sprite.fillCircle(playerPos + 6, playerY + 2, 2, COL_LOVE);
  // Bras tendus pour attraper
  sprite.drawLine(playerPos - 12, playerY - 5, playerPos - 20, playerY - 15, COL_TEXT);
  sprite.drawLine(playerPos + 12, playerY - 5, playerPos + 20, playerY - 15, COL_TEXT);
  
  // Cadeaux qui tombent
  uint16_t giftColors[] = {COL_LOVE, COL_PLAY, COL_HAPPY, COL_ACCENT, COL_CLEAN};
  for (int i = 0; i < 5; i++) {
    if (giftActive[i] && giftY[i] < SCREEN_HEIGHT) {
      int gx = giftX[i];
      int gy = giftY[i];
      uint16_t col = giftColors[i % 5];
      
      // Dessiner le cadeau (petit paquet avec nœud)
      sprite.fillRoundRect(gx - 10, gy - 10, 20, 20, 3, col);
      // Ruban
      sprite.drawLine(gx, gy - 10, gx, gy + 10, COL_TEXT);
      sprite.drawLine(gx - 10, gy, gx + 10, gy, COL_TEXT);
      // Nœud
      sprite.fillCircle(gx - 3, gy - 12, 3, COL_TEXT);
      sprite.fillCircle(gx + 3, gy - 12, 3, COL_TEXT);
    }
  }
  
  // Indicateurs boutons en bas
  sprite.fillTriangle(25, SCREEN_HEIGHT - 6, 40, SCREEN_HEIGHT - 12, 40, SCREEN_HEIGHT, COL_PLAY);
  sprite.fillTriangle(SCREEN_WIDTH - 25, SCREEN_HEIGHT - 6, SCREEN_WIDTH - 40, SCREEN_HEIGHT - 12, SCREEN_WIDTH - 40, SCREEN_HEIGHT, COL_HAPPY);
  
  sprite.pushSprite(0, 0);
}

void drawGameResult() {
  sprite.fillSprite(COL_BG);
  
  int cx = SCREEN_WIDTH / 2;
  int cy = SCREEN_HEIGHT / 2;
  
  if (gameWon) {
    // Victoire !
    // Étoiles qui tournent
    for (int i = 0; i < 8; i++) {
      float angle = (i * 45 + animFrame * 5) * PI / 180.0;
      int sx = cx + cos(angle) * 45;
      int sy = cy + sin(angle) * 45;
      sprite.fillCircle(sx, sy, 4, COL_PLAY);
    }
    
    // Gros check vert
    sprite.fillCircle(cx, cy, 30, COL_HAPPY);
    sprite.drawLine(cx - 15, cy, cx - 5, cy + 12, COL_TEXT);
    sprite.drawLine(cx - 5, cy + 12, cx + 15, cy - 10, COL_TEXT);
    sprite.drawLine(cx - 14, cy + 1, cx - 4, cy + 13, COL_TEXT);
    sprite.drawLine(cx - 4, cy + 13, cx + 16, cy - 9, COL_TEXT);
    
  } else {
    // Perdu
    sprite.fillCircle(cx, cy, 30, COL_DANGER);
    sprite.drawLine(cx - 10, cy - 10, cx + 10, cy + 10, COL_TEXT);
    sprite.drawLine(cx + 10, cy - 10, cx - 10, cy + 10, COL_TEXT);
    sprite.drawLine(cx - 9, cy - 10, cx + 11, cy + 10, COL_TEXT);
    sprite.drawLine(cx + 11, cy - 10, cx - 9, cy + 10, COL_TEXT);
  }
  
  sprite.pushSprite(0, 0);
}

void updateMiniGame() {
  unsigned long now = millis();
  unsigned long elapsed = now - gameStartTime;
  
  switch (currentGame) {
    // ========== JEU 1: ATTRAPE-ÉTOILE ==========
    case GAME_CATCH_STAR:
      if (gamePhase == 0) {
        // Intro
        if (elapsed > 1000) {
          gamePhase = 1;
          gameStartTime = now;
          gameData[0] = random(2);  // Première étoile
        }
      } else if (gamePhase == 1) {
        // Jeu en cours
        // Nouvelle étoile si pas d'étoile active
        if (gameData[0] < 0 && now - gameLastUpdate > 300) {
          gameData[0] = random(2);
          gameLastUpdate = now;
        }
        
        // Timeout pour l'étoile (1.5 secondes)
        if (gameData[0] >= 0 && now - gameLastUpdate > 1500) {
          gameData[0] = -1;  // Étoile disparaît (raté)
          gameLastUpdate = now;
        }
        
        // Vérifier appui
        if (gameData[0] >= 0) {
          if ((btnLeftPressed && gameData[0] == 0) || (btnRightPressed && gameData[0] == 1)) {
            // Bonne réponse !
            gameScore++;
            gameData[0] = -1;
            gameLastUpdate = now;
            
            if (gameScore >= gameTarget) {
              gameWon = true;
              gamePhase = 3;
              gameStartTime = now;
            }
          } else if ((btnLeftPressed && gameData[0] == 1) || (btnRightPressed && gameData[0] == 0)) {
            // Mauvaise réponse
            gameData[0] = -1;
            gameLastUpdate = now;
          }
        }
        
        // Timeout global (10 secondes)
        if (elapsed > 10000) {
          gameWon = (gameScore >= gameTarget);
          gamePhase = 3;
          gameStartTime = now;
        }
        
        drawGameCatchStar();
      }
      break;
      
    // ========== JEU 2: STOP LA BARRE ==========
    case GAME_STOP_BAR:
      if (gamePhase == 0) {
        if (elapsed > 1000) {
          gamePhase = 1;
          gameStartTime = now;
        }
      } else if (gamePhase == 1) {
        // Déplacer la barre
        float speed = 0.015 + gameScore * 0.005;  // Accélère avec le score
        gameBarPos += speed * gameBarDir;
        if (gameBarPos >= 1.0) {
          gameBarPos = 1.0;
          gameBarDir = -1;
        } else if (gameBarPos <= 0.0) {
          gameBarPos = 0.0;
          gameBarDir = 1;
        }
        
        // Appui sur un bouton = stop
        if (btnLeftPressed || btnRightPressed) {
          // Vérifier si dans la zone (0.35 à 0.65)
          if (gameBarPos >= 0.35 && gameBarPos <= 0.65) {
            gameScore++;
            if (gameScore >= gameTarget) {
              gameWon = true;
              gamePhase = 3;
              gameStartTime = now;
            }
          }
          // Reset pour le prochain
          gameBarPos = 0;
          gameBarDir = 1;
        }
        
        // Timeout (15 secondes)
        if (elapsed > 15000) {
          gameWon = (gameScore >= gameTarget);
          gamePhase = 3;
          gameStartTime = now;
        }
        
        drawGameStopBar();
      }
      break;
      
    // ========== JEU 3: SIMON ==========
    case GAME_SIMON:
      if (gamePhase == 0) {
        if (elapsed > 1000) {
          gamePhase = 1;  // Montrer la séquence
          gameStartTime = now;
        }
      } else if (gamePhase == 1) {
        // Montrer la séquence
        if (elapsed > (gameTarget + 1) * 600) {
          gamePhase = 2;  // Passer à la réponse
          gameDataIndex = 0;
          gameStartTime = now;
        }
        drawGameSimon();
      } else if (gamePhase == 2) {
        // Attendre la réponse du joueur
        if (btnLeftPressed) {
          if (gameData[gameDataIndex] == 0) {
            gameDataIndex++;
          } else {
            // Erreur !
            gameWon = false;
            gamePhase = 3;
            gameStartTime = now;
          }
        }
        if (btnRightPressed) {
          if (gameData[gameDataIndex] == 1) {
            gameDataIndex++;
          } else {
            // Erreur !
            gameWon = false;
            gamePhase = 3;
            gameStartTime = now;
          }
        }
        
        // Vérifié si terminé
        if (gameDataIndex >= gameTarget) {
          gameWon = true;
          gamePhase = 3;
          gameStartTime = now;
        }
        
        // Timeout (10 secondes pour répondre)
        if (elapsed > 10000) {
          gameWon = false;
          gamePhase = 3;
          gameStartTime = now;
        }
        
        drawGameSimon();
      }
      break;
      
    // ========== JEU 4: TAP HEART ==========
    case GAME_TAP_HEART:
      if (gamePhase == 0) {
        if (elapsed > 1000) {
          gamePhase = 1;
          gameStartTime = now;
          heartSide = -1;
          heartTime = 0;
        }
      } else if (gamePhase == 1) {
        // Faire apparaître un cœur si aucun n'est actif
        if (heartSide < 0 && now - heartTime > 400) {
          heartSide = random(2);  // 0 = gauche (jaune), 1 = droite (vert)
          heartTime = now;
        }
        
        // Vérifier timeout du cœur (1.5 secondes)
        if (heartSide >= 0 && now - heartTime > 1500) {
          heartSide = -1;  // Cœur disparaît (raté)
          heartTime = now;
        }
        
        // Vérifier appui
        if (heartSide >= 0) {
          if ((btnLeftPressed && heartSide == 0) || (btnRightPressed && heartSide == 1)) {
            // Bonne réponse !
            gameScore++;
            heartSide = -1;
            heartTime = now;
            
            if (gameScore >= gameTarget) {
              gameWon = true;
              gamePhase = 3;
              gameStartTime = now;
            }
          } else if ((btnLeftPressed && heartSide == 1) || (btnRightPressed && heartSide == 0)) {
            // Mauvais bouton - le cœur disparaît
            heartSide = -1;
            heartTime = now;
          }
        }
        
        // Timeout global (12 secondes)
        if (elapsed > 12000) {
          gameWon = (gameScore >= gameTarget);
          gamePhase = 3;
          gameStartTime = now;
        }
        
        drawGameTapHeart();
      }
      break;
      
    // ========== JEU 5: ATTRAPE LES CADEAUX ==========
    case GAME_CATCH:
      if (gamePhase == 0) {
        if (elapsed > 1000) {
          gamePhase = 1;
          gameStartTime = now;
          gameLastUpdate = now;
          // Initialiser tous les cadeaux comme inactifs
          for (int i = 0; i < 5; i++) {
            giftActive[i] = 0;
          }
        }
      } else if (gamePhase == 1) {
        // Déplacer le joueur
        if (btnLeftPressed && playerPos > 50) {
          playerPos -= 35;
        }
        if (btnRightPressed && playerPos < SCREEN_WIDTH - 50) {
          playerPos += 35;
        }
        
        // Générer cadeaux à intervalles aléatoires
        if (now - gameLastUpdate > (unsigned long)(500 + random(400))) {
          gameLastUpdate = now;
          // Trouver un slot libre
          for (int i = 0; i < 5; i++) {
            if (!giftActive[i]) {
              // Position X vraiment aléatoire sur toute la largeur
              giftX[i] = 40 + random(SCREEN_WIDTH - 80);
              giftY[i] = -15;  // Commence au-dessus de l'écran
              giftActive[i] = 1;
              break;
            }
          }
        }
        
        // Déplacer cadeaux et vérifier collisions
        for (int i = 0; i < 5; i++) {
          if (giftActive[i]) {
            giftY[i] += 3;  // Vitesse de chute
            
            // Vérifier si on attrape le cadeau
            if (giftY[i] > SCREEN_HEIGHT - 50 && giftY[i] < SCREEN_HEIGHT - 25) {
              if (abs(giftX[i] - playerPos) < 22) {
                // Attrapé !
                giftActive[i] = 0;
                gameScore++;
                
                if (gameScore >= gameTarget) {
                  gameWon = true;
                  gamePhase = 3;
                  gameStartTime = now;
                }
              }
            }
            
            // Cadeau tombé au sol (raté)
            if (giftY[i] > SCREEN_HEIGHT) {
              giftActive[i] = 0;
            }
          }
        }
        
        // Timeout global (15 secondes)
        if (elapsed > 15000) {
          gameWon = (gameScore >= gameTarget);
          gamePhase = 3;
          gameStartTime = now;
        }
        
        drawGameCatch();
      }
      break;
  }
  
  // Phase de résultat
  if (gamePhase == 3) {
    drawGameResult();
    if (now - gameStartTime > 1500) {
      // Fin du mini-jeu
      if (gameWon) {
        int happinessBefore = pet.happiness;
        pet.happiness = min(100, pet.happiness + 35);
        pet.love += 3;
        // Progression basée sur le bonheur gagné
        addEvolutionProgress(1, happinessBefore, pet.happiness);
      }
      // Pas de pénalité si perdu (jeu bienveillant)
      currentState = STATE_MAIN;
      needsRedraw = true;
    }
  }
}

// ============== ACTIONS ==============

// Vérifier si une action est disponible
bool isActionAvailable(MenuOption action) {
  // Pour l'œuf, seul le câlin est disponible
  if (pet.stage == STAGE_EGG && action != MENU_LOVE) {
    return false;
  }
  return true;
}

void doAction(MenuOption action) {
  // Vérifier si l'action est disponible
  if (!isActionAvailable(action)) {
    return;
  }
  
  // Sauvegarder les stats avant l'action
  int hungerBefore = pet.hunger;
  int happinessBefore = pet.happiness;
  int cleanlinessBefore = pet.cleanliness;
  
  switch (action) {
    case MENU_FEED:
      pet.hunger = min(100, pet.hunger + 30);
      pet.love += 2;
      pet.actionsToday++;
      // Progression basée sur combien on a rempli la faim
      addEvolutionProgress(0, hungerBefore, pet.hunger);
      break;
      
    case MENU_PLAY:
      // Lancer un mini-jeu (la progression sera ajoutée si gagné)
      initMiniGame();
      pet.actionsToday++;
      // Pas de progression ici, c'est géré dans updateMiniGame
      break;
      
    case MENU_CLEAN:
      pet.cleanliness = min(100, pet.cleanliness + 40);
      pet.love += 2;
      pet.actionsToday++;
      // Progression basée sur combien on a nettoyé
      addEvolutionProgress(2, cleanlinessBefore, pet.cleanliness);
      break;
      
    case MENU_LOVE:
      // Pour l'œuf, système spécial
      if (pet.stage == STAGE_EGG) {
        pet.love += 5;
        addEggProgress(20);  // L'œuf progresse vite avec l'amour
      } else {
        pet.happiness = min(100, pet.happiness + 25);
        pet.love += 5;
        // Progression basée sur combien on a rempli le bonheur
        addEvolutionProgress(1, happinessBefore, pet.happiness);
      }
      pet.actionsToday++;
      break;
      
    case MENU_MEET:
      meetingInProgress = true;
      petReceived = false;
      pet.actionsToday++;
      // Petite progression fixe pour la rencontre
      if (!isNapping() && pet.stage > STAGE_EGG) {
        pet.evolutionProgress = min(99, pet.evolutionProgress + 5);
      }
      break;
  }
  
  time_t now;
  time(&now);
  pet.lastCare = now;
}

// ============== MACHINE À ÉTATS ==============

void handleState() {
  switch (currentState) {
    case STATE_BOOT: {
      // Animation de chargement minimaliste (cercle)
      tft.fillScreen(COL_BG);
      for (int i = 0; i <= 100; i += 5) {
        int startAngle = 0;
        int endAngle = i * 360 / 100;
        // Arc simple avec des lignes
        for (int a = startAngle; a < endAngle; a += 10) {
          float rad = a * PI / 180.0;
          int x = SCREEN_WIDTH/2 + cos(rad) * 25;
          int y = SCREEN_HEIGHT/2 + sin(rad) * 25;
          tft.fillCircle(x, y, 3, COL_ACCENT);
        }
        delay(30);
      }
      
      // Charger le pet
      if (!loadPet()) {
        initPet();
      }
      
      // Sauvegarder l'ancien temps AVANT connexion WiFi
      uint32_t oldSavedTime = pet.savedTime;
      
      // Connexion WiFi (peut modifier pet.savedTime)
      connectWiFi();
      
      // Init ESP-NOW
      WiFi.mode(WIFI_STA);
      initESPNow();
      
      // Calculer temps hors ligne avec l'ancien savedTime
      calculateOfflineTime(oldSavedTime);
      
      // Marquer non nouveau
      pet.isNew = false;
      savePet();
      
      // Lire batterie
      batteryPercent = readBattery();
      
      currentState = isSleepTime() ? STATE_SLEEP : STATE_MAIN;
      needsRedraw = true;
      break;
    }
      
    case STATE_MAIN:
      if (isSleepTime()) {
        currentState = STATE_SLEEP;
        needsRedraw = true;
        break;
      }
      
      if (btnLeftPressed) {
        // GPIO 2 (jaune) : défiler vers la droite
        selectedMenu = (MenuOption)((selectedMenu + 1) % MENU_COUNT);
        needsRedraw = true;
      }
      if (btnRightPressed) {
        // Vérifier si l'action est disponible
        if (isActionAvailable(selectedMenu)) {
          doAction(selectedMenu);
          if (selectedMenu == MENU_MEET) {
            currentState = STATE_MEET;
          } else if (selectedMenu == MENU_PLAY) {
            currentState = STATE_MINIGAME;
          } else {
            currentState = STATE_ACTION;
          }
          needsRedraw = true;
        }
        // Si pas disponible, ne rien faire (l'icône est déjà grisée)
      }
      
      if (needsRedraw) {
        drawMainScreen();
        needsRedraw = false;
      }
      break;
      
    case STATE_ACTION:
      drawActionScreen(selectedMenu);
      delay(1200);
      currentState = STATE_MAIN;
      needsRedraw = true;
      break;
      
    case STATE_MEET:
      if (needsRedraw || animFrame % 3 == 0) {
        drawMeetScreen();
        needsRedraw = false;
      }
      
      if (petReceived && meetingInProgress) {
        pet.happiness = min(100, pet.happiness + 20);
        pet.love += 10;
        meetingInProgress = false;
        delay(2000);
        currentState = STATE_MAIN;
        needsRedraw = true;
      }
      
      if (btnRightPressed || btnLeftPressed) {
        meetingInProgress = false;
        currentState = STATE_MAIN;
        needsRedraw = true;
      }
      break;
      
    case STATE_SLEEP:
      if (needsRedraw || animFrame % 2 == 0) {
        drawSleepScreen();
        needsRedraw = false;
      }
      
      if (!isSleepTime()) {
        pet.energy = 100;
        currentState = STATE_MAIN;
        needsRedraw = true;
      }
      break;
      
    case STATE_EVOLVE:
      if (needsRedraw || animFrame % 2 == 0) {
        drawEvolveScreen();
        needsRedraw = false;
      }
      
      if (btnRightPressed || btnLeftPressed) {
        currentState = STATE_MAIN;
        needsRedraw = true;
        savePet();
      }
      break;
      
    case STATE_DEEPSLEEP_ANIM:
      drawDeepSleepAnimation();
      delay(60);
      
      // Fin de l'animation
      if (deepSleepFrame > 50) {
        // Éteindre l'écran
        tft.writecommand(TFT_DISPOFF);
        tft.writecommand(TFT_SLPIN);
        
        // Configurer réveil
        esp_sleep_enable_ext0_wakeup(GPIO_NUM_13, HIGH);
        
        // Deep sleep
        esp_deep_sleep_start();
      }
      break;
      
    case STATE_MINIGAME:
      // Phase d'intro
      if (gamePhase == 0) {
        drawMiniGameIntro();
      }
      // Le reste est géré par updateMiniGame()
      updateMiniGame();
      break;
  }
}

// ============== DEEP SLEEP ==============

void checkDeepSleep() {
  if (digitalRead(SLEEP_PIN) == LOW && currentState != STATE_DEEPSLEEP_ANIM) {
    // Sauvegarder
    savePet();
    
    // Lancer l'animation
    deepSleepFrame = 0;
    currentState = STATE_DEEPSLEEP_ANIM;
  }
}

// ============== SETUP & LOOP ==============

void setup() {
  Serial.begin(115200);
  Serial.println("Demarrage Petit Compagnon...");
  
  // Petit délai pour stabiliser les GPIO après le boot
  delay(100);
  
  // Pins boutons
  // Note: GPIO 2 et 15 sont des strapping pins, mais fonctionnent après le boot
  if (BTN_ACTIVE_HIGH) {
    pinMode(BTN_LEFT, INPUT_PULLDOWN);
    pinMode(BTN_RIGHT, INPUT_PULLDOWN);
  } else {
    pinMode(BTN_LEFT, INPUT_PULLUP);
    pinMode(BTN_RIGHT, INPUT_PULLUP);
  }
  pinMode(SLEEP_PIN, INPUT_PULLUP);
  pinMode(ADC_PIN, INPUT);
  
  // Debug: afficher l'état initial des boutons
  Serial.print("BTN_LEFT (GPIO ");
  Serial.print(BTN_LEFT);
  Serial.print("): ");
  Serial.println(digitalRead(BTN_LEFT));
  Serial.print("BTN_RIGHT (GPIO ");
  Serial.print(BTN_RIGHT);
  Serial.print("): ");
  Serial.println(digitalRead(BTN_RIGHT));
  
  // Écran
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(COL_BG);
  
  // Sprite double buffering
  sprite.createSprite(SCREEN_WIDTH, SCREEN_HEIGHT);
  sprite.setTextWrap(false);
  
  // Random
  randomSeed(analogRead(0) + millis());
  
  currentState = STATE_BOOT;
}

void loop() {
  unsigned long now = millis();
  
  readButtons();
  
  // Debug boutons (à commenter une fois que ça marche)
  if (btnLeftPressed) {
    Serial.println("BTN LEFT pressed!");
  }
  if (btnRightPressed) {
    Serial.println("BTN RIGHT pressed!");
  }
  
  checkDeepSleep();
  
  // Animation
  if (now - lastAnimation > ANIMATION_SPEED) {
    lastAnimation = now;
    animFrame++;
    if (currentState == STATE_MAIN || currentState == STATE_SLEEP || 
        currentState == STATE_MEET || currentState == STATE_EVOLVE) {
      needsRedraw = true;
    }
  }
  
  // Batterie (toutes les 30 secondes)
  if (now - lastBatteryCheck > 30000) {
    lastBatteryCheck = now;
    batteryPercent = readBattery();
  }
  
  updateStats();
  
  // Sauvegarde périodique
  if (now - lastSave > SAVE_INTERVAL) {
    lastSave = now;
    savePet();
  }
  
  handleState();
  
  delay(10);
}
