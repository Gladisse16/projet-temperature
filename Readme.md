# Système de Surveillance de Température
### Arduino + C++ + MySQL + Dashboard HTML

---

## Architecture du projet

```
temperature_system/
├── arduino_temp_sensor.ino   # Firmware Arduino (capteur DHT22)
├── main.cpp                  # Application C++ (liaison série + MySQL)
├── schema.sql                # Script de création de la base de données
├── dashboard.html            # Tableau de bord web (standalone)
├── CMakeLists.txt            # Build system (CMake)
└── README.md
```

### Flux de données

```
[DHT22] ──JSON──> [Arduino Uno] ──USB/Série──> [App C++] ──SQL──> [MySQL]
                                                    |
                                              [dashboard.html] ← données
```

---

## Matériel requis

| Composant         | Quantité | Notes                          |
|-------------------|----------|--------------------------------|
| Arduino Uno/Nano  | 1        | Tout modèle avec port série    |
| Capteur DHT22     | 1        | Ou DHT11 (changer `DHTTYPE`)   |
| Résistance 10 kΩ  | 1        | Pull-up DATA ↔ VCC             |
| Câble USB         | 1        | Arduino ↔ PC                   |

### Câblage DHT22

```
DHT22 Pin 1 (VCC)  ──── Arduino 5V
DHT22 Pin 2 (DATA) ──── Arduino D2  (+ résistance 10kΩ vers VCC)
DHT22 Pin 4 (GND)  ──── Arduino GND

LED verte  ──── D13 (lecture OK)
LED rouge  ──── D12 (erreur)
```

---

## Installation

### 1. Arduino IDE
```
Bibliothèques requises (Sketch → Include Library → Manage Libraries) :
  - DHT sensor library (Adafruit)
  - Adafruit Unified Sensor
```
Ouvrir `arduino_temp_sensor.ino`, sélectionner le bon port, Upload.

---

### 2. MySQL

```bash
# Installer MySQL
sudo apt install mysql-server    # Linux
brew install mysql               # macOS

# Créer la base de données
mysql -u root -p < schema.sql
```

Modifier les identifiants dans `main.cpp` (section `Config`) :
```cpp
constexpr const char* DB_USER = "votre_user";
constexpr const char* DB_PASS = "votre_mot_de_passe";
```

---

### 3. Compilation C++

#### Linux / macOS
```bash
# Dépendances
sudo apt install libserialport-dev libmysqlclient-dev cmake build-essential

# Build
mkdir build && cd build
cmake ..
make -j4

# Lancement
./temp_monitor
```

#### Windows (avec vcpkg)
```powershell
vcpkg install libserialport mysql-connector-c
cmake .. -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build . --config Release
.\Release\temp_monitor.exe
```

---

## Configuration du port série

Modifier dans `main.cpp` :
```cpp
// Linux
constexpr const char* SERIAL_PORT = "/dev/ttyACM0";  // ou ttyUSB0
// Windows
constexpr const char* SERIAL_PORT = "COM3";           // adapter selon Gestionnaire de périphériques
// macOS
constexpr const char* SERIAL_PORT = "/dev/cu.usbmodem14201";
```

---

## Dashboard HTML

Ouvrir `dashboard.html` directement dans un navigateur.

**En mode simulation** (pas d'Arduino connecté) : les données sont générées automatiquement.

**Connexion à MySQL réelle** : brancher un backend intermédiaire (Node.js/PHP/Python) qui expose une API REST lisant la base MySQL, puis modifier la fonction `simulateSensor()` dans le HTML pour faire un `fetch()` vers cette API.

---

## Requêtes SQL utiles

```sql
-- 10 dernières lectures
SELECT * FROM temperature_readings ORDER BY id DESC LIMIT 10;

-- Moyenne par heure aujourd'hui
SELECT * FROM hourly_stats WHERE hour >= CURDATE();

-- Toutes les alertes de chaleur
SELECT * FROM temperature_readings 
WHERE alert_level = 'high' ORDER BY timestamp DESC;

-- Statistiques du jour
SELECT * FROM daily_stats WHERE day = CURDATE();
```

---

## Seuils d'alerte (modifiables dans `main.cpp`)

```cpp
constexpr float TEMP_HIGH_ALERT = 30.0f;  // °C — alerte chaleur
constexpr float TEMP_LOW_ALERT  =  5.0f;  // °C — alerte froid
```