-- ____________________________________________________
-- Battery weather station: reports
--
-- SPDX-License-Identifier:    MIT
-- ____________________________________________________

-- --8<-- [start:latest]
-- The latest reading of each station, and how old it is
SELECT station, temperature, humidity, pressure_hpa, recorded_at,
       DATEDIFF(MINUTE, recorded_at, SYSUTCDATETIME()) AS minutes_ago
FROM (
    SELECT station, temperature, humidity, pressure_hpa, recorded_at,
           ROW_NUMBER() OVER (PARTITION BY station ORDER BY recorded_at DESC, id DESC) AS n
    FROM dbo.weather
) AS w
WHERE n = 1;
-- --8<-- [end:latest]

-- --8<-- [start:daily]
-- Daily minimum, maximum and average, over the last 30 days
SELECT station,
       CAST(recorded_at AS DATE) AS day,
       MIN(temperature)          AS min_temperature,
       MAX(temperature)          AS max_temperature,
       AVG(temperature)          AS avg_temperature,
       AVG(humidity)             AS avg_humidity
FROM dbo.weather
WHERE recorded_at > DATEADD(DAY, -30, SYSUTCDATETIME())
GROUP BY station, CAST(recorded_at AS DATE)
ORDER BY station, day;
-- --8<-- [end:daily]

-- --8<-- [start:pressure_trend]
-- Pressure change over the last 3 hours: a fall of more than
-- 3 hPa often means worse weather is on its way
SELECT station,
       MAX(CASE WHEN n_new = 1 THEN pressure_hpa END)
         - MAX(CASE WHEN n_old = 1 THEN pressure_hpa END) AS change_hpa
FROM (
    SELECT station, pressure_hpa,
           ROW_NUMBER() OVER (PARTITION BY station ORDER BY recorded_at DESC, id DESC) AS n_new,
           ROW_NUMBER() OVER (PARTITION BY station ORDER BY recorded_at ASC, id ASC)  AS n_old
    FROM dbo.weather
    WHERE recorded_at > DATEADD(HOUR, -3, SYSUTCDATETIME())
) AS w
GROUP BY station;
-- --8<-- [end:pressure_trend]

-- --8<-- [start:missing]
-- Stations that haven't reported for an hour: a flat battery,
-- or out of Wi-Fi range
SELECT station, MAX(recorded_at) AS last_reading
FROM dbo.weather
GROUP BY station
HAVING MAX(recorded_at) < DATEADD(HOUR, -1, SYSUTCDATETIME());
-- --8<-- [end:missing]
