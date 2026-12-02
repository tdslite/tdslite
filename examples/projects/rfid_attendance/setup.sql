-- ____________________________________________________
-- RFID attendance and access: tables and permissions
--
-- Run in the database the reader logs in to (db_name in
-- the sketch), e.g. with sqlcmd or SQL Server Management
-- Studio.
--
-- SPDX-License-Identifier:    MIT
-- ____________________________________________________

-- --8<-- [start:tables]
CREATE TABLE dbo.cards (
    uid    VARCHAR(20)  NOT NULL PRIMARY KEY, -- hex, as the reader sends it
    holder NVARCHAR(64) NOT NULL,
    active BIT          NOT NULL DEFAULT 1
);

CREATE TABLE dbo.scans (
    id         INT IDENTITY PRIMARY KEY,
    uid        VARCHAR(20) NOT NULL,
    reader     VARCHAR(32) NOT NULL,
    accepted   BIT         NOT NULL,
    scanned_at DATETIME2   NOT NULL DEFAULT SYSUTCDATETIME()
);
CREATE INDEX ix_scans_uid ON dbo.scans (uid, scanned_at);
GO

-- Logs the scan, and returns one row: accepted (1 or 0) and the
-- card holder (NULL for unknown cards). Unknown cards are logged
-- too, so you can see who tried, and add their cards.
CREATE PROCEDURE dbo.scan_card
    @uid    VARCHAR(20),
    @reader VARCHAR(32)
AS
BEGIN
    SET NOCOUNT ON;
    DECLARE @holder NVARCHAR(64), @active BIT;
    SELECT @holder = holder, @active = active FROM dbo.cards WHERE uid = @uid;
    DECLARE @accepted BIT = CASE WHEN @active = 1 THEN 1 ELSE 0 END;
    INSERT INTO dbo.scans (uid, reader, accepted) VALUES (@uid, @reader, @accepted);
    SELECT @accepted AS accepted, @holder AS holder;
END
GO
-- --8<-- [end:tables]

-- --8<-- [start:login]
-- The reader may only report scans. Run CREATE LOGIN in master.
CREATE LOGIN door_reader WITH PASSWORD = '<a long random password>';
CREATE USER door_reader FOR LOGIN door_reader;
GRANT EXECUTE ON dbo.scan_card TO door_reader;
GO
-- --8<-- [end:login]
