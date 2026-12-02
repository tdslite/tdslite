-- ____________________________________________________
-- Energy monitor: tables and permissions
--
-- Run in the database the monitor logs in to (db_name in
-- the sketch), e.g. with sqlcmd or SQL Server Management
-- Studio.
--
-- SPDX-License-Identifier:    MIT
-- ____________________________________________________

-- --8<-- [start:tables]
CREATE TABLE dbo.energy (
    id           BIGINT IDENTITY PRIMARY KEY,
    meter        VARCHAR(32) NOT NULL,
    voltage      REAL        NOT NULL,
    current_a    REAL        NOT NULL,
    power_w      REAL        NOT NULL,
    energy_wh    INT         NOT NULL, -- the meter's counter, in Wh
    frequency    REAL        NOT NULL,
    power_factor REAL        NOT NULL,
    recorded_at  DATETIME2   NOT NULL DEFAULT SYSUTCDATETIME()
);
CREATE INDEX ix_energy_meter ON dbo.energy (meter, recorded_at);
GO

CREATE PROCEDURE dbo.add_energy
    @meter        VARCHAR(32),
    @voltage      REAL,
    @current_a    REAL,
    @power_w      REAL,
    @energy_wh    INT,
    @frequency    REAL,
    @power_factor REAL
AS
    INSERT INTO dbo.energy (meter, voltage, current_a, power_w, energy_wh, frequency, power_factor)
    VALUES (@meter, @voltage, @current_a, @power_w, @energy_wh, @frequency, @power_factor);
GO
-- --8<-- [end:tables]

-- --8<-- [start:login]
-- The monitor may only add readings. Run CREATE LOGIN in master.
CREATE LOGIN energy WITH PASSWORD = '<a long random password>';
CREATE USER energy FOR LOGIN energy;
GRANT EXECUTE ON dbo.add_energy TO energy;
GO
-- --8<-- [end:login]
