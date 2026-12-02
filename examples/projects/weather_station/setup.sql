-- ____________________________________________________
-- Battery weather station: tables and permissions
--
-- Run in the database the station logs in to (db_name in
-- the sketch), e.g. with sqlcmd or SQL Server Management
-- Studio.
--
-- SPDX-License-Identifier:    MIT
-- ____________________________________________________

-- --8<-- [start:tables]
CREATE TABLE dbo.weather (
    id           INT IDENTITY PRIMARY KEY,
    station      VARCHAR(32) NOT NULL,
    temperature  REAL        NOT NULL,
    humidity     REAL        NOT NULL,
    pressure_hpa REAL        NOT NULL,
    recorded_at  DATETIME2   NOT NULL DEFAULT SYSUTCDATETIME()
);
CREATE INDEX ix_weather_station ON dbo.weather (station, recorded_at);
GO

-- Rejects readings that a working BME280 can't produce (e.g. after
-- a loose wire). THROW makes the call fail on the device.
CREATE PROCEDURE dbo.add_weather
    @station      VARCHAR(32),
    @temperature  REAL,
    @humidity     REAL,
    @pressure_hpa REAL
AS
BEGIN
    IF @temperature NOT BETWEEN -40 AND 85 OR @humidity NOT BETWEEN 0 AND 100
       OR @pressure_hpa NOT BETWEEN 300 AND 1100
        THROW 50001, 'Reading out of the BME280''s range', 1;
    INSERT INTO dbo.weather (station, temperature, humidity, pressure_hpa)
    VALUES (@station, @temperature, @humidity, @pressure_hpa);
END
GO
-- --8<-- [end:tables]

-- --8<-- [start:login]
-- The station may only add readings. Run CREATE LOGIN in master.
CREATE LOGIN weather WITH PASSWORD = '<a long random password>';
CREATE USER weather FOR LOGIN weather;
GRANT EXECUTE ON dbo.add_weather TO weather;
GO
-- --8<-- [end:login]
