# HA Energy Store

`ha_energy_store` is the device-side data adapter for Home Assistant Energy
cards. It owns the WebSocket request lifecycle and exposes bounded C snapshots;
LVGL views do not retain transport-owned `cJSON` values.

The Store is enabled while `screen.json` contains an Energy Sources Table,
Energy Distribution card, Energy Usage Graph, or date selector for its
`collection_key`. After Home Assistant authentication it requests, in order:

1. `energy/get_prefs`
2. `get_config`
3. `config/entity_registry/get_entries` for Gas display precision, when needed
4. `render_template` to discover CO2 Signal entities without downloading the
   full entity registry
5. `energy/info`
6. `recorder/get_statistics_metadata`
7. `recorder/statistics_during_period`

Each configured `collection_key` has its own Store.
The date selector's arrows and detail-page Save publish an inclusive local-time
range to that Store. Explicit selections are converted with the device timezone
before the request; whole-day ends include the final millisecond used by the HA
frontend. The device timezone must match the timezone used by the HA frontend.
The time service retains the current offset and next DST transition, but not
historical transitions, so older selections across a DST change may differ.
The no-selection default range keeps its existing behavior. Explicit selections
request `change` statistics and add the returned buckets into one value per
source. As in the frontend, requests use hourly buckets for ranges up to three
calendar days, daily buckets for longer ranges, and monthly buckets for ranges
covering whole months and spanning more than 35 days.
The Store refreshes at 20 minutes past each hour, after HA reconnects, and
retries transient errors after 30 seconds.

For every selected period, the Store keeps per-source totals for Energy Sources
Table and groups statistics into bounded buckets. It applies the same allocation
order as the HA frontend to derive Grid, Solar, Battery and Home flows for the
Energy Distribution snapshot before discarding the temporary buckets.

The Distribution card also uses the first matching CO2 Signal entity with a
percent unit to request fossil-energy consumption. It derives low-carbon energy
and its Home share from that result. Template discovery is a temporary
`render_template` subscription and is canceled after its initial value arrives.
If discovery or fossil-energy data is unavailable, the Distribution card keeps
showing its electricity-only data.

Energy values participating in Distribution are normalized to kWh using their
statistics metadata. Gas and water retain their configured units. Battery SOC
entities from Energy preferences are acquired through the shared
`ha_entity_store`; capacity-weighted SOC changes update the Distribution
snapshot without repeating Recorder requests. Periods that do not include the
current time do not expose a current SOC.

Without an explicit selection, the Store requests the complete current local
day, matching the Home Assistant frontend's start-of-day through end-of-day
range. Before 01:00 it requests the complete previous day until the new day's
first hourly statistic is available.

The source table and worker stack prefer PSRAM. Public callers read data with
`ha_energy_store_get_snapshot()`, `ha_energy_store_get_source()`, and
`ha_energy_store_get_distribution_snapshot()` all copy under the Store mutex,
so returned values do not depend on JSON lifetimes. Recorder response JSON and
the temporary Distribution buckets are released after each refresh.

`collection_key` groups Energy cards on the screen. Date selectors and data
cards with the same key share one Store and stay in sync. A missing or empty key
uses the default Energy Store.

