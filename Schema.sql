
-- Création de la base de données
CREATE DATABASE IF NOT EXISTS temperature_db
    CHARACTER SET utf8mb4
    COLLATE utf8mb4_unicode_ci;

USE temperature_db;

-- ── Table principale des relevés ──────────────────────────────
CREATE TABLE IF NOT EXISTS temperature_readings (
    id            INT AUTO_INCREMENT PRIMARY KEY,
    timestamp     DATETIME         NOT NULL,
    temperature   DECIMAL(5,1)     NOT NULL  COMMENT 'Température en °C',
    humidity      DECIMAL(5,1)     NOT NULL  COMMENT 'Humidité relative en %',
    alert_level   ENUM('none','high','low') DEFAULT 'none',
    arduino_id    BIGINT           DEFAULT 0 COMMENT 'Identifiant de lecture Arduino',
    INDEX idx_timestamp (timestamp),
    INDEX idx_alert     (alert_level)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- ── Table des alertes ─────────────────────────────────────────
CREATE TABLE IF NOT EXISTS alerts (
    id            INT AUTO_INCREMENT PRIMARY KEY,
    timestamp     DATETIME         NOT NULL,
    alert_type    VARCHAR(50)      NOT NULL,
    temperature   DECIMAL(5,1),
    message       VARCHAR(255),
    acknowledged  BOOLEAN          DEFAULT FALSE,
    INDEX idx_ts  (timestamp)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- ── Vue : statistiques horaires ───────────────────────────────
CREATE OR REPLACE VIEW hourly_stats AS
SELECT
    DATE_FORMAT(timestamp, '%Y-%m-%d %H:00:00') AS hour,
    ROUND(AVG(temperature), 1)                  AS avg_temp,
    ROUND(MIN(temperature), 1)                  AS min_temp,
    ROUND(MAX(temperature), 1)                  AS max_temp,
    ROUND(AVG(humidity),    1)                  AS avg_hum,
    COUNT(*)                                    AS readings_count
FROM temperature_readings
GROUP BY hour
ORDER BY hour DESC;

-- ── Vue : statistiques journalières ──────────────────────────
CREATE OR REPLACE VIEW daily_stats AS
SELECT
    DATE(timestamp)                             AS day,
    ROUND(AVG(temperature), 1)                  AS avg_temp,
    ROUND(MIN(temperature), 1)                  AS min_temp,
    ROUND(MAX(temperature), 1)                  AS max_temp,
    ROUND(AVG(humidity),    1)                  AS avg_hum,
    COUNT(*)                                    AS readings_count,
    SUM(alert_level != 'none')                  AS alert_count
FROM temperature_readings
GROUP BY day
ORDER BY day DESC;

-- ── Procédure : nettoyage automatique (> 90 jours) ───────────
DELIMITER $$
CREATE PROCEDURE IF NOT EXISTS cleanup_old_data()
BEGIN
    DELETE FROM temperature_readings
    WHERE timestamp < DATE_SUB(NOW(), INTERVAL 90 DAY);
    SELECT ROW_COUNT() AS deleted_rows;
END$$
DELIMITER ;

-- ── Événement : nettoyage automatique chaque dimanche ─────────
SET GLOBAL event_scheduler = ON;

CREATE EVENT IF NOT EXISTS auto_cleanup
    ON SCHEDULE EVERY 1 WEEK
    STARTS CURRENT_TIMESTAMP
    DO CALL cleanup_old_data();

-- ── Données de test (optionnel) ───────────────────────────────
-- INSERT INTO temperature_readings (timestamp, temperature, humidity, alert_level)
-- VALUES
--   (NOW() - INTERVAL 10 MINUTE, 22.5, 55.0, 'none'),
--   (NOW() - INTERVAL  8 MINUTE, 23.1, 54.5, 'none'),
--   (NOW() - INTERVAL  6 MINUTE, 31.2, 52.0, 'high'),
--   (NOW() - INTERVAL  4 MINUTE, 24.0, 56.1, 'none'),
--   (NOW() - INTERVAL  2 MINUTE, 23.8, 55.8, 'none');

-- Vérification
SELECT 'Base de données temperature_db créée avec succès' AS message;
SHOW TABLES;