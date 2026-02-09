# 🐣 Petit Compagnon

**Créature virtuelle de poche pour TTGO T-Display (ESP32)**

Un petit ami virtuel à élever et faire évoluer ! Prenez soin de lui en le nourrissant, jouant avec lui, le nettoyant et lui donnant de l'amour. Regardez-le grandir et débloquer de nouvelles formes.

![ESP32](https://img.shields.io/badge/ESP32-TTGO_T--Display-blue)
![License](https://img.shields.io/badge/license-MIT-green)
![Version](https://img.shields.io/badge/version-17-orange)

## ✨ Fonctionnalités

- 🥚 **17 stades d'évolution** : Œuf → Bébé → Enfant → Ado → Adulte (chacun avec 3 variantes)
- 🎮 **5 mini-jeux** : Attrape-étoile, Stop-barre, Simon, Tape-cœur, Attrape
- 📊 **4 stats à gérer** : Faim, Bonheur, Propreté, Amour
- 🌙 **Cycle jour/nuit** : Le compagnon dort la nuit (configurable)
- 🔋 **Indicateur batterie** : Affichage en temps réel
- ⏰ **Horloge NTP** : Synchronisation automatique via WiFi
- 💤 **Deep sleep** : Économie d'énergie avec animation
- 📡 **ESP-NOW** : Rencontre entre compagnons (fonctionnalité expérimentale)
- 💾 **Sauvegarde persistante** : Les données survivent aux redémarrages
- ⏱️ **Temps hors-ligne** : Les stats évoluent même appareil éteint

## 📷 Aperçu

```
┌────────────────────────────────────┐
│ 🍃▓▓▓░ 🎲▓▓░░ 💧▓▓▓░ ❤️▓░░░  12:34 🔋│
│                                    │
│  ■                    ┌──┐         │
│  ▲     ╭───╮          │▓▓│         │
│  ●     │ ◕◕│   ✧      │▓▓│         │
│        │ ᴗᴗ│     ✧    │░░│         │
│        ╰┬─┬╯          │░░│         │
│         └─┘           └──┘         │
│                                    │
│     🍃   🎲   💧   ❤️   👋         │
│          ▲                         │
└────────────────────────────────────┘
```

## 🛠️ Matériel requis

- **TTGO T-Display** (ESP32 avec écran TFT 135x240)
- Câble USB-C pour programmation et charge

### Brochage

| Fonction | GPIO |
|----------|------|
| Bouton Gauche | 2 |
| Bouton Droit | 15 |
| Deep Sleep | 13 |
| Batterie (ADC) | 34 |

## 📦 Installation

### Prérequis

1. [Arduino IDE](https://www.arduino.cc/en/software) ou [PlatformIO](https://platformio.org/)
2. Support ESP32 installé
3. Bibliothèque **TFT_eSPI** configurée pour TTGO T-Display

### Configuration TFT_eSPI

Dans le fichier `User_Setup_Select.h` de la bibliothèque TFT_eSPI, décommentez :
```cpp
#include <User_Setups/Setup25_TTGO_T_Display.h>
```

### Configuration WiFi

Modifiez ces lignes dans le code :
```cpp
#define WIFI_SSID "VotreSSID"
#define WIFI_PASSWORD "VotreMotDePasse"
```

### Heures de sommeil

Ajustez selon vos préférences :
```cpp
#define SLEEP_START_HOUR 19  // Début du sommeil (19h30)
#define SLEEP_START_MIN 30
#define WAKE_HOUR 8          // Réveil (8h00)
#define WAKE_MIN 0
```

### Upload

1. Connectez le TTGO T-Display en USB
2. Sélectionnez la carte "ESP32 Dev Module" 
3. Uploadez le sketch

## 🎮 Comment jouer

### Navigation

- **Bouton Gauche (GPIO 2)** : Déplacer le curseur
- **Bouton Droit (GPIO 15)** : Valider l'action
- **Appui long Droit** : Deep sleep (économie batterie)

### Actions

| Icône | Action | Effet |
|-------|--------|-------|
| 🍃 | Nourrir | +Faim |
| 🎲 | Jouer | +Bonheur (lance un mini-jeu) |
| 💧 | Nettoyer | +Propreté |
| ❤️ | Câliner | +Amour |
| 👋 | Rencontrer | Cherche d'autres compagnons via ESP-NOW |

### Système d'évolution

Le compagnon évolue en prenant soin de lui :

1. **Attendez que les stats baissent** (surtout en dessous de 30%)
2. **Effectuez des actions variées** pour gagner des points d'évolution
3. **Plus la stat est basse**, plus l'action rapporte de points
4. **Après ~15 actions bien placées**, le compagnon évolue !
5. **Sieste post-évolution** : 3-5 minutes de repos

### Stades d'évolution

```
🥚 Œuf
 ↓
👶 Bébé → ■ Carré bleu → ▲ Triangle rouge → ● Rond jaune
 ↓
🧒 Enfant → ■ → ▲ → ●
 ↓
🧑 Ado (avec bras) → ■ → ▲ → ●
 ↓
👤 Adulte (avec queue) → ■ → ▲ → ●  ← Forme finale !
```

### Indicateurs visuels

- **Barre verticale droite** : Progression vers l'évolution
- **Cases à gauche** : Accessoires débloqués (■▲●)
- **Points colorés** : Tournent autour du personnage selon le dernier accessoire
- **Mini-icône en bas à gauche** : Forme actuelle (œuf/bébé/enfant/ado/adulte)

## ⚙️ Mécanique des stats

### Décroissance

Les stats baissent automatiquement :
- **Toutes les 2 minutes** : -1 point sur chaque stat
- **100% → 0%** en environ **3h20**
- Fonctionne aussi **appareil éteint** (calculé au redémarrage)

### Gains de points d'évolution

| Niveau de stat avant action | Points gagnés |
|-----------------------------|---------------|
| 0-15% (critique) | Maximum |
| 15-30% (bas) | Moyen |
| 30-50% (correct) | Faible |
| >50% (bon) | Aucun ! |

**Conseil** : Attendez que les stats descendent avant d'agir pour maximiser la progression !

## 🎲 Mini-jeux

| Jeu | Description | Contrôles |
|-----|-------------|-----------|
| ⭐ Attrape-étoile | Attrapez les étoiles qui tombent | Gauche/Droite pour bouger |
| 📊 Stop-barre | Arrêtez la barre dans la zone verte | Droite pour stopper |
| 🎵 Simon | Mémorisez et reproduisez la séquence | Gauche/Droite pour choisir |
| 💗 Tape-cœur | Appuyez au bon rythme | Droite au bon moment |
| 🎯 Attrape | Attrapez les objets qui tombent | Gauche/Droite pour bouger |

## 🔧 Dépannage

### Les boutons ne fonctionnent pas

Vérifiez la polarité dans le code :
```cpp
#define BTN_ACTIVE_HIGH false  // true si pressé = HIGH
```

### L'heure n'est pas synchronisée

- Vérifiez vos identifiants WiFi
- Assurez-vous d'avoir une connexion internet

### Les stats ne baissent pas hors-ligne

- Le WiFi doit se connecter au démarrage pour synchroniser l'heure NTP
- Sans WiFi, le temps hors-ligne ne peut pas être calculé

### Réinitialiser les données

Incrémentez `PROGRAM_VERSION` dans le code et re-uploadez.

## 📁 Structure du projet

```
petit-compagnon/
├── petit_compagnon.ino    # Code principal
└── README.md              # Ce fichier
```

## 🤝 Contribution

Les contributions sont les bienvenues ! N'hésitez pas à :
- 🐛 Signaler des bugs
- 💡 Proposer des fonctionnalités
- 🔧 Soumettre des pull requests

## 📄 Licence

Ce projet est sous licence MIT. Voir le fichier [LICENSE](LICENSE) pour plus de détails.

## 🙏 Crédits

- Développé avec l'aide de Claude (Anthropic)
- Bibliothèque [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI) par Bodmer
- Inspiré par les créatures virtuelles de poche des années 90

---

**Fait avec ❤️ pour les makers et les enfants curieux !**
