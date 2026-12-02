-- ____________________________________________________
-- RFID attendance and access: managing cards, reports
--
-- SPDX-License-Identifier:    MIT
-- ____________________________________________________

-- --8<-- [start:cards]
-- Add a card: the UID is printed on the serial monitor when an
-- unknown card is scanned, and logged in dbo.scans
INSERT INTO dbo.cards (uid, holder) VALUES ('04A23B1C', N'Ada Lovelace');

-- Block a lost card; its scans are still logged
UPDATE dbo.cards SET active = 0 WHERE uid = '04A23B1C';

-- Unknown cards scanned in the last week
SELECT uid, COUNT(*) AS scans, MAX(scanned_at) AS last_scan
FROM dbo.scans
WHERE accepted = 0 AND uid NOT IN (SELECT uid FROM dbo.cards)
  AND scanned_at > DATEADD(DAY, -7, SYSUTCDATETIME())
GROUP BY uid;
-- --8<-- [end:cards]

-- --8<-- [start:attendance]
-- Attendance: first and last scan of each person per day, over the
-- last 30 days
SELECT c.holder,
       CAST(s.scanned_at AS DATE)   AS day,
       MIN(s.scanned_at)            AS first_scan,
       MAX(s.scanned_at)            AS last_scan,
       DATEDIFF(MINUTE, MIN(s.scanned_at), MAX(s.scanned_at)) / 60.0 AS hours
FROM dbo.scans AS s
JOIN dbo.cards AS c ON c.uid = s.uid
WHERE s.accepted = 1 AND s.scanned_at > DATEADD(DAY, -30, SYSUTCDATETIME())
GROUP BY c.holder, CAST(s.scanned_at AS DATE)
ORDER BY day, c.holder;
-- --8<-- [end:attendance]

-- --8<-- [start:today]
-- Who has scanned in today
SELECT DISTINCT c.holder
FROM dbo.scans AS s
JOIN dbo.cards AS c ON c.uid = s.uid
WHERE s.accepted = 1 AND s.scanned_at >= CAST(SYSUTCDATETIME() AS DATE);
-- --8<-- [end:today]
