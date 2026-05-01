
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <chrono>
#include <csignal>
#include <iomanip>
#include <ctime>
#include <stdexcept>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <libserialport.h>
#include <mysql.h>

//  CONFIGURATION
namespace Config {
    #ifdef _WIN32
        constexpr const char* SERIAL_PORT = "COM3";
    #else
        constexpr const char* SERIAL_PORT = "/dev/ttyACM0";
    #endif
    constexpr int BAUD_RATE = 9600;

    constexpr const char* DB_HOST   = "localhost";
    constexpr const char* DB_USER   = "root";
    constexpr const char* DB_PASS   = "";
    constexpr const char* DB_NAME   = "temperature_db";
    constexpr unsigned int DB_PORT  = 3306;

    constexpr float TEMP_HIGH_ALERT = 30.0f;
    constexpr float TEMP_LOW_ALERT  = 5.0f;
    constexpr int   SIM_INTERVAL_MS = 2000;
    constexpr const char* LOG_FILE  = "temperature.log";
}

//  STRUCTURES
struct SensorData {
    float       temperature = 0.0f;
    float       humidity    = 0.0f;
    std::string status      = "ok";
    std::string message;
    long        id          = 0;
    bool        valid       = false;
};

//  SIGNAL HANDLER
std::atomic<bool> running{true};
void signalHandler(int) {
    std::cout << "\n[INFO] Arret demande...\n";
    running = false;
}

//  LOGGER
class Logger {
public:
    Logger(const std::string& filename) : file_(filename, std::ios::app) {}

    void log(const std::string& level, const std::string& msg) {
        auto now = std::time(nullptr);
        char buf[20];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
        std::string line = "[" + std::string(buf) + "] [" + level + "] " + msg;
        std::cout << line << "\n";
        if (file_.is_open()) file_ << line << "\n" << std::flush;
    }

    void info (const std::string& m) { log("INFO ", m); }
    void warn (const std::string& m) { log("WARN ", m); }
    void error(const std::string& m) { log("ERROR", m); }

private:
    std::ofstream file_;
};


//  SIMULATEUR DE CAPTEUR (sans Arduino)

class Simulator {
public:
    SensorData generate() {
        auto now  = std::time(nullptr);
        auto* tm  = std::localtime(&now);
        float hour = static_cast<float>(tm->tm_hour)
                   + static_cast<float>(tm->tm_min) / 60.0f;

        float base  = 20.0f + 6.0f * std::sin((hour - 6.0f) * 3.14159f / 12.0f);
        float noise = (static_cast<float>(std::rand()) / RAND_MAX - 0.5f) * 2.0f;

        SensorData d;
        d.temperature = std::round((base + noise) * 10.0f) / 10.0f;
        d.humidity    = std::round((55.0f + (static_cast<float>(std::rand()) / RAND_MAX - 0.5f) * 10.0f) * 10.0f) / 10.0f;
        d.status      = "ok";
        d.id          = ++counter_;
        d.valid       = true;
        return d;
    }
private:
    long counter_ = 0;
};

//  PARSEUR JSON
class JsonParser {
public:
    static bool getFloat(const std::string& json, const std::string& key, float& out) {
        std::string search = "\"" + key + "\":";
        auto pos = json.find(search);
        if (pos == std::string::npos) return false;
        pos += search.size();
        try { out = std::stof(json.substr(pos)); return true; }
        catch (...) { return false; }
    }
    static bool getLong(const std::string& json, const std::string& key, long& out) {
        std::string search = "\"" + key + "\":";
        auto pos = json.find(search);
        if (pos == std::string::npos) return false;
        pos += search.size();
        try { out = std::stol(json.substr(pos)); return true; }
        catch (...) { return false; }
    }
    static bool getString(const std::string& json, const std::string& key, std::string& out) {
        std::string search = "\"" + key + "\":\"";
        auto pos = json.find(search);
        if (pos == std::string::npos) return false;
        pos += search.size();
        auto end = json.find('"', pos);
        if (end == std::string::npos) return false;
        out = json.substr(pos, end - pos);
        return true;
    }
    static SensorData parse(const std::string& line) {
        SensorData d;
        if (line.empty() || line[0] != '{') return d;
        getString(line, "status", d.status);
        getFloat (line, "temp",   d.temperature);
        getFloat (line, "hum",    d.humidity);
        getLong  (line, "id",     d.id);
        getString(line, "msg",    d.message);
        d.valid = (d.status == "ok" || d.status == "alert");
        return d;
    }
};

//  PORT SERIE
class SerialPort {
public:
    SerialPort(const std::string& port, int baud, Logger& log)
        : portName_(port), baud_(baud), log_(log), sp_(nullptr) {}
    ~SerialPort() { close(); }

    bool open() {
        if (sp_list_ports(&portList_) != SP_OK) return false;
        if (sp_get_port_by_name(portName_.c_str(), &sp_) != SP_OK) {
            sp_free_port_list(portList_); return false;
        }
        if (sp_open(sp_, SP_MODE_READ) != SP_OK) {
            sp_free_port(sp_); sp_ = nullptr; return false;
        }
        sp_set_baudrate(sp_, baud_);
        sp_set_bits(sp_, 8);
        sp_set_parity(sp_, SP_PARITY_NONE);
        sp_set_stopbits(sp_, 1);
        sp_set_flowcontrol(sp_, SP_FLOWCONTROL_NONE);
        log_.info("Port serie ouvert : " + portName_);
        return true;
    }

    void close() {
        if (sp_) { sp_close(sp_); sp_free_port(sp_); sp_ = nullptr; }
        if (portList_) { sp_free_port_list(portList_); portList_ = nullptr; }
    }

    std::string readLine(int timeout_ms = 3000) {
        if (!sp_) return "";
        std::string line;
        char ch;
        auto deadline = std::chrono::steady_clock::now()
                      + std::chrono::milliseconds(timeout_ms);
        while (std::chrono::steady_clock::now() < deadline) {
            int n = sp_nonblocking_read(sp_, &ch, 1);
            if (n == 1) {
                if (ch == '\n') return line;
                if (ch != '\r') line += ch;
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
        return line;
    }

    bool isOpen() const { return sp_ != nullptr; }

private:
    std::string  portName_;
    int          baud_;
    Logger&      log_;
    sp_port*     sp_       = nullptr;
    sp_port**    portList_ = nullptr;
};

//  BASE DE DONNEES MYSQL
class Database {
public:
    Database(Logger& log) : log_(log), conn_(nullptr) {}
    ~Database() { disconnect(); }

    bool connect() {
        conn_ = mysql_init(nullptr);
        if (!conn_) { log_.error("mysql_init() echoue"); return false; }
        bool reconnect = true;
        mysql_options(conn_, MYSQL_OPT_RECONNECT, &reconnect);
        if (!mysql_real_connect(conn_,
                Config::DB_HOST, Config::DB_USER, Config::DB_PASS,
                Config::DB_NAME, Config::DB_PORT, nullptr, 0)) {
            log_.error("Connexion MySQL echouee : " + std::string(mysql_error(conn_)));
            mysql_close(conn_); conn_ = nullptr;
            return false;
        }
        log_.info("Connecte a MySQL : " + std::string(Config::DB_HOST)
                + "/" + std::string(Config::DB_NAME));
        createTable();
        return true;
    }

    void disconnect() {
        if (conn_) { mysql_close(conn_); conn_ = nullptr; }
    }

    bool insertReading(const SensorData& d) {
        if (!conn_) return false;
        auto now = std::time(nullptr);
        char ts[20];
        std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
        std::string alert = "none";
        if (d.temperature >= Config::TEMP_HIGH_ALERT) alert = "high";
        if (d.temperature <= Config::TEMP_LOW_ALERT)  alert = "low";
        std::ostringstream sql;
        sql << "INSERT INTO temperature_readings "
            << "(timestamp, temperature, humidity, alert_level, arduino_id) VALUES ("
            << "'" << ts << "',"
            << std::fixed << std::setprecision(1) << d.temperature << ","
            << std::fixed << std::setprecision(1) << d.humidity    << ","
            << "'" << alert << "'," << d.id << ")";
        if (mysql_query(conn_, sql.str().c_str()) != 0) {
            log_.error("INSERT echoue : " + std::string(mysql_error(conn_)));
            return false;
        }
        return true;
    }

    void printLastReadings(int n = 10) {
        if (!conn_) return;
        std::string sql =
            "SELECT timestamp, temperature, humidity, alert_level "
            "FROM temperature_readings ORDER BY id DESC LIMIT " + std::to_string(n);
        if (mysql_query(conn_, sql.c_str()) != 0) return;
        MYSQL_RES* result = mysql_store_result(conn_);
        if (!result) return;
        std::cout << "\n+----------------------+-------+--------+---------+\n";
        std::cout <<   "|  Timestamp           | Temp  | Humid. | Alerte  |\n";
        std::cout <<   "+----------------------+-------+--------+---------+\n";
        MYSQL_ROW row;
        while ((row = mysql_fetch_row(result))) {
            printf("| %-20s | %4s C | %5s%% | %-7s |\n",
                   row[0], row[1], row[2], row[3]);
        }
        std::cout << "+----------------------+-------+--------+---------+\n\n";
        mysql_free_result(result);
    }

private:
    void createTable() {
        const char* sql = R"(
            CREATE TABLE IF NOT EXISTS temperature_readings (
                id          INT AUTO_INCREMENT PRIMARY KEY,
                timestamp   DATETIME     NOT NULL,
                temperature DECIMAL(5,1) NOT NULL,
                humidity    DECIMAL(5,1) NOT NULL,
                alert_level ENUM('none','high','low') DEFAULT 'none',
                arduino_id  BIGINT DEFAULT 0,
                INDEX idx_ts (timestamp)
            ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
        )";
        if (mysql_query(conn_, sql) == 0)
            log_.info("Table 'temperature_readings' prete");
    }
    Logger& log_;
    MYSQL*  conn_;
};

//  AFFICHAGE CONSOLE

void printReading(const SensorData& d, bool simMode) {
    auto now = std::time(nullptr);
    char ts[20];
    std::strftime(ts, sizeof(ts), "%H:%M:%S", std::localtime(&now));
    std::string alert;
    if      (d.temperature >= Config::TEMP_HIGH_ALERT) alert = " [!] CHALEUR";
    else if (d.temperature <= Config::TEMP_LOW_ALERT)  alert = " [!] FROID";
    std::string src = simMode ? "[SIM]" : "[ARD]";
    std::cout << std::fixed << std::setprecision(1);
    std::cout << src << " [" << ts << "] "
              << "Temp: " << std::setw(5) << d.temperature << " C  |  "
              << "Hum:  " << std::setw(5) << d.humidity    << " %"
              << alert << "\n";
}

//  MAIN
int main() {
    std::signal(SIGINT,  signalHandler);
    std::signal(SIGTERM, signalHandler);
    std::srand(static_cast<unsigned>(std::time(nullptr)));

    Logger logger(Config::LOG_FILE);
    logger.info("=== Demarrage du systeme de surveillance ===");

    // Connexion MySQL
    Database db(logger);
    if (!db.connect()) {
        logger.error("Impossible de se connecter a MySQL.");
        return 1;
    }

    // Tentative port serie Arduino (non bloquant)
    SerialPort serial(Config::SERIAL_PORT, Config::BAUD_RATE, logger);
    bool arduinoMode = serial.open();

    if (arduinoMode) {
        logger.info("Mode : ARDUINO REEL sur " + std::string(Config::SERIAL_PORT));
        std::this_thread::sleep_for(std::chrono::seconds(2));
    } else {
        logger.warn("Arduino non detecte - Mode SIMULATION active");
        logger.info("Donnees simulees toutes les "
                  + std::to_string(Config::SIM_INTERVAL_MS / 1000) + " secondes");
    }

    std::cout << "\n+---------------------------------------------------+\n";
    std::cout <<   "|  Systeme de Surveillance de Temperature v1.0      |\n";
    std::cout <<   "|  Mode : ";
    std::cout << (arduinoMode ? "ARDUINO REEL                  " : "SIMULATION                    ");
    std::cout <<   "|\n";
    std::cout <<   "|  Ctrl+C pour arreter                               |\n";
    std::cout <<   "+---------------------------------------------------+\n\n";

    Simulator sim;
    int successCount = 0;
    int errorCount   = 0;

    while (running) {
        SensorData data;

        if (arduinoMode) {
            std::string line = serial.readLine(5000);
            if (line.empty()) continue;
            if (line[0] == '#') { logger.info("Arduino: " + line); continue; }
            data = JsonParser::parse(line);
            if (data.status == "error") {
                logger.warn("Erreur capteur: " + data.message);
                errorCount++; continue;
            }
            if (!data.valid) { logger.warn("Ligne invalide: " + line); continue; }
        } else {
            std::this_thread::sleep_for(
                std::chrono::milliseconds(Config::SIM_INTERVAL_MS));
            data = sim.generate();
        }

        printReading(data, !arduinoMode);

        if (db.insertReading(data)) {
            successCount++;
        } else {
            logger.warn("Echec insertion MySQL");
            errorCount++;
        }

        if (successCount > 0 && successCount % 20 == 0) {
            logger.info("Enregistrements: " + std::to_string(successCount)
                      + " | Erreurs: " + std::to_string(errorCount));
            db.printLastReadings(5);
        }
    }

    logger.info("Arret - Total enregistre: " + std::to_string(successCount)
              + " | Erreurs: " + std::to_string(errorCount));
    db.printLastReadings(10);
    return 0;
}



