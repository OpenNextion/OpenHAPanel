import { derived, readable, type Readable } from 'svelte/store';
import { homeAssistantWebSocket } from '@/wsForHA';
import { homeAssistantStore } from '@/stores/homeassistant';
import type { EnergyData, EnergyRange, EnergySource } from '@/types/energy';
import type { IHassStateEntry } from '@/types/haRegistry';
import { getHassEntityStateStore } from './haRegistry';
import { energyConnectionKey, loadEnergyData, loadEnergyDateData, loadEnergyUsageData } from '@/services/hassEnergy';

export interface EnergyCollectionState { loading: boolean; data?: EnergyData; error?: string }
interface Collection { state: Readable<EnergyCollectionState>; refresh: () => void; setRange: (range: EnergyRange | undefined) => void }
interface CollectionEntry { date: Collection; energy: Collection; usage: Collection }
const collections = new Map<string, CollectionEntry>();

/** Reuse state subscriptions so SOC/capacity updates never refetch historical energy. */
export function getEnergyBatteryStates(sources: EnergySource[]): Readable<ReadonlyMap<string, IHassStateEntry>> {
    const ids = new Set<string>();
    for (const source of sources) {
        if (source.type !== 'battery') continue;
        for (const id of [source.stat_soc, source.entity_capacity]) {
            if (typeof id === 'string' && id) ids.add(id);
        }
    }

    if (!ids.size) return readable<ReadonlyMap<string, IHassStateEntry>>(new Map<string, IHassStateEntry>());

    const entityIds = Array.from(ids);
    const stateStores: Readable<IHassStateEntry | undefined>[] = entityIds.map((id) => getHassEntityStateStore(id));
    return derived<typeof stateStores, ReadonlyMap<string, IHassStateEntry>>(stateStores, (states) => {
        const statesById = new Map<string, IHassStateEntry>();
        states.forEach((state, index) => {
            if (state) statesById.set(entityIds[index], state);
        });
        return statesById;
    });
}

/** Collections share a date range, while a read-only date card never requests statistics. */
export function getEnergyCollection(key: string, dateOnly = false, usage = false): Collection {
    let entry = collections.get(key);
    if (!entry) {
        let selectedRange: EnergyRange | undefined;
        const refreshers = new Set<() => void>();
        const refresh = () => refreshers.forEach((update) => update());
        const setRange = (range: EnergyRange | undefined) => { selectedRange = range; refresh(); };
        const create = (load: typeof loadEnergyData): Collection => {
            const state = readable<EnergyCollectionState>({ loading: true }, (set) => {
                let active = true, revision = 0, lastLoaded = 0, pending = false;
                let snapshot: EnergyCollectionState = { loading: true };
                const update = async () => {
                    const current = ++revision;
                    pending = true;
                    snapshot = { ...snapshot, loading: true, error: undefined };
                    set(snapshot);
                    try {
                        const data = await load(selectedRange);
                        if (!active || current !== revision) return;
                        snapshot = { loading: false, data }; lastLoaded = Date.now();
                    } catch (error) {
                        if (!active || current !== revision) return;
                        snapshot = { ...snapshot, loading: false, error: error instanceof Error ? error.message : 'Failed to load energy data' };
                    } finally {
                        if (active && current === revision) { pending = false; set(snapshot); }
                    }
                };
                const trigger = () => { void update(); };
                refreshers.add(trigger);
                let connection = energyConnectionKey();
                const unsubscribeConnection = homeAssistantStore.subscribe(() => {
                    const nextConnection = energyConnectionKey();
                    if (connection === nextConnection) return;
                    connection = nextConnection;
                    snapshot = { loading: true };
                    trigger();
                });
                trigger();
                const timer = setInterval(() => {
                    if (!pending && homeAssistantWebSocket.isAuthenticated() && (snapshot.error || Date.now() - lastLoaded >= 60_000)) trigger();
                }, 5_000);
                return () => {
                    active = false; revision++; clearInterval(timer); unsubscribeConnection(); refreshers.delete(trigger);
                    if (!refreshers.size && collections.get(key) === entry) collections.delete(key);
                };
            });
            return { state, refresh, setRange };
        };
        entry = { date: create(loadEnergyDateData), energy: create(loadEnergyData), usage: create(loadEnergyUsageData) };
        collections.set(key, entry);
    }
    return dateOnly ? entry.date : usage ? entry.usage : entry.energy;
}
