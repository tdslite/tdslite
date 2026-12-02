-- ____________________________________________________
-- MQTT to SQL Server bridge: reading the stored messages
--
-- The examples assume Tasmota's SENSOR messages, e.g.
-- topic "tele/livingroom/SENSOR" with the payload
-- {"Time":"...","AM2301":{"Temperature":21.5,"Humidity":40.2}}
-- Change the JSON paths for your devices.
--
-- SPDX-License-Identifier:    MIT
-- ____________________________________________________

-- --8<-- [start:latest]
-- The latest message of each topic
SELECT topic, payload, received_at
FROM (
    SELECT topic, payload, received_at,
           ROW_NUMBER() OVER (PARTITION BY topic ORDER BY received_at DESC, id DESC) AS n
    FROM dbo.mqtt_messages
) AS m
WHERE n = 1;
-- --8<-- [end:latest]

-- --8<-- [start:json]
-- Values out of the JSON payloads, one row per message
SELECT PARSENAME(REPLACE(topic, '/', '.'), 2)               AS device,
       CAST(JSON_VALUE(payload, '$.AM2301.Temperature') AS REAL) AS temperature,
       CAST(JSON_VALUE(payload, '$.AM2301.Humidity') AS REAL)    AS humidity,
       received_at
FROM dbo.mqtt_messages
WHERE topic LIKE 'tele/%/SENSOR' AND ISJSON(payload) = 1;
-- --8<-- [end:json]

-- --8<-- [start:hourly]
-- Hourly average temperature per device, over the last day
SELECT PARSENAME(REPLACE(topic, '/', '.'), 2)                       AS device,
       DATEADD(HOUR, DATEDIFF(HOUR, 0, received_at), 0)             AS hour,
       AVG(CAST(JSON_VALUE(payload, '$.AM2301.Temperature') AS REAL)) AS temperature
FROM dbo.mqtt_messages
WHERE topic LIKE 'tele/%/SENSOR' AND ISJSON(payload) = 1
  AND received_at > DATEADD(DAY, -1, SYSUTCDATETIME())
GROUP BY PARSENAME(REPLACE(topic, '/', '.'), 2), DATEADD(HOUR, DATEDIFF(HOUR, 0, received_at), 0)
ORDER BY device, hour;
-- --8<-- [end:hourly]

-- --8<-- [start:cleanup]
-- Delete messages older than 90 days (e.g. from a SQL Server Agent job)
DELETE FROM dbo.mqtt_messages WHERE received_at < DATEADD(DAY, -90, SYSUTCDATETIME());
-- --8<-- [end:cleanup]
