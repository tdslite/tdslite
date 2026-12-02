-- ____________________________________________________
-- Energy monitor: consumption reports
--
-- energy_wh is the meter's counter. Consumption over a
-- period is the sum of the increases between readings;
-- a drop (the counter was reset) counts as zero.
--
-- SPDX-License-Identifier:    MIT
-- ____________________________________________________

-- --8<-- [start:daily]
-- Daily consumption in kWh, over the last 30 days
WITH steps AS (
    SELECT meter, recorded_at,
           energy_wh - LAG(energy_wh) OVER (PARTITION BY meter ORDER BY recorded_at, id) AS step_wh
    FROM dbo.energy
    WHERE recorded_at > DATEADD(DAY, -31, SYSUTCDATETIME())
)
SELECT meter,
       CAST(recorded_at AS DATE)                                      AS day,
       SUM(CASE WHEN step_wh > 0 THEN step_wh ELSE 0 END) / 1000.0    AS kwh
FROM steps
WHERE recorded_at > DATEADD(DAY, -30, SYSUTCDATETIME())
GROUP BY meter, CAST(recorded_at AS DATE)
ORDER BY meter, day;
-- --8<-- [end:daily]

-- --8<-- [start:monthly]
-- Monthly consumption and cost; set your price per kWh
DECLARE @price_per_kwh DECIMAL(6, 4) = 0.30;
WITH steps AS (
    SELECT meter, recorded_at,
           energy_wh - LAG(energy_wh) OVER (PARTITION BY meter ORDER BY recorded_at, id) AS step_wh
    FROM dbo.energy
)
SELECT meter,
       DATEFROMPARTS(YEAR(recorded_at), MONTH(recorded_at), 1)       AS month,
       SUM(CASE WHEN step_wh > 0 THEN step_wh ELSE 0 END) / 1000.0   AS kwh,
       SUM(CASE WHEN step_wh > 0 THEN step_wh ELSE 0 END) / 1000.0 * @price_per_kwh AS cost
FROM steps
GROUP BY meter, DATEFROMPARTS(YEAR(recorded_at), MONTH(recorded_at), 1)
ORDER BY meter, month;
-- --8<-- [end:monthly]

-- --8<-- [start:profile]
-- Average power by hour of the day, over the last 7 days: when
-- the house uses the most
SELECT meter,
       DATEPART(HOUR, recorded_at) AS hour_utc,
       AVG(power_w)                AS avg_power_w,
       MAX(power_w)                AS peak_power_w
FROM dbo.energy
WHERE recorded_at > DATEADD(DAY, -7, SYSUTCDATETIME())
GROUP BY meter, DATEPART(HOUR, recorded_at)
ORDER BY meter, hour_utc;
-- --8<-- [end:profile]

-- --8<-- [start:standby]
-- Standby load: the lowest 5-minute average power of each night
-- (00:00 - 05:00 UTC), over the last 7 nights
SELECT meter, CAST(slot AS DATE) AS night, MIN(avg_w) AS standby_w
FROM (
    SELECT meter,
           DATEADD(MINUTE, DATEDIFF(MINUTE, 0, recorded_at) / 5 * 5, 0) AS slot,
           AVG(power_w) AS avg_w
    FROM dbo.energy
    WHERE recorded_at > DATEADD(DAY, -7, SYSUTCDATETIME())
      AND DATEPART(HOUR, recorded_at) < 5
    GROUP BY meter, DATEADD(MINUTE, DATEDIFF(MINUTE, 0, recorded_at) / 5 * 5, 0)
) AS s
GROUP BY meter, CAST(slot AS DATE)
ORDER BY meter, night;
-- --8<-- [end:standby]
