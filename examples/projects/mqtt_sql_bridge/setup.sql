-- ____________________________________________________
-- MQTT to SQL Server bridge: tables and permissions
--
-- Run in the database the bridge logs in to (db_name in
-- the sketch), e.g. with sqlcmd or SQL Server Management
-- Studio. Needs SQL Server 2016 or later for the JSON
-- functions in queries.sql.
--
-- SPDX-License-Identifier:    MIT
-- ____________________________________________________

-- --8<-- [start:tables]
CREATE TABLE dbo.mqtt_messages (
    id          BIGINT IDENTITY PRIMARY KEY,
    topic       VARCHAR(128) NOT NULL,
    payload     VARCHAR(512) NOT NULL,
    received_at DATETIME2    NOT NULL DEFAULT SYSUTCDATETIME()
);
CREATE INDEX ix_mqtt_messages_topic ON dbo.mqtt_messages (topic, received_at);
GO

CREATE PROCEDURE dbo.store_message
    @topic   VARCHAR(128),
    @payload VARCHAR(512)
AS
    INSERT INTO dbo.mqtt_messages (topic, payload) VALUES (@topic, @payload);
GO
-- --8<-- [end:tables]

-- --8<-- [start:login]
-- The bridge may only store messages. Run CREATE LOGIN in master.
CREATE LOGIN mqtt_bridge WITH PASSWORD = '<a long random password>';
CREATE USER mqtt_bridge FOR LOGIN mqtt_bridge;
GRANT EXECUTE ON dbo.store_message TO mqtt_bridge;
GO
-- --8<-- [end:login]
