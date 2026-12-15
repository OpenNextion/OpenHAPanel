import { writable, type Readable } from 'svelte/store';
import { getHassStatisticMetadata, getHassStatistics } from '@/services/hassStatistics';
import { haRegistryStore } from '@/stores/haRegistry';
import { homeAssistantWebSocket } from '@/wsForHA';
import type { IHassStatisticMetadata, IHassStatisticPoint, THassStatisticsPeriod, THassStatisticsType } from '@/types/statistics';

export interface StatisticsQuery {
    entities: string[];
    types: THassStatisticsType[];
    period: THassStatisticsPeriod;
    daysToShow: number;
    unit: string;
}

interface StatisticsQueryState {
    statistics: Record<string, IHassStatisticPoint[]>;
    metadata: ReadonlyMap<string, IHassStatisticMetadata>;
    loading: boolean;
    hasLoaded: boolean;
    error: string;
}

interface StatisticsQueryStore extends Readable<StatisticsQueryState> {
    refresh: () => Promise<void>;
}

const queries = new Map<string, StatisticsQueryStore>();

/** Matching screen cards and previews share one request and refresh timer. */
export function getStatisticsQueryStore(query: StatisticsQuery): StatisticsQueryStore {
    const key = JSON.stringify(query);
    const existing = queries.get(key);
    if (existing) return existing;
    let snapshot: StatisticsQueryState = {
        statistics: {}, metadata: new Map(), loading: true, hasLoaded: false, error: '',
    };
    let active = false;
    let ready = false;
    let revision = 0;
    let inFlight: Promise<void> | undefined;
    let metadata: IHassStatisticMetadata[] | undefined;
    let timer: ReturnType<typeof setInterval> | undefined;
    const publish = (patch: Partial<StatisticsQueryState>) => {
        snapshot = { ...snapshot, ...patch };
        state.set(snapshot);
    };
    const refresh = () => {
        if (!active || !ready || !homeAssistantWebSocket.isAuthenticated()) return Promise.resolve();
        if (inFlight) return inFlight;
        const requestRevision = ++revision;
        const isCurrent = () => active && ready && revision === requestRevision;
        publish({ loading: !snapshot.hasLoaded, error: '' });
        inFlight = (async () => {
            try {
                const nextMetadata = metadata ?? await getHassStatisticMetadata();
                if (!isCurrent()) return;
                const statistics = await getHassStatistics(query.entities, query.period, query.daysToShow, query.types, query.unit || undefined, nextMetadata);
                if (!isCurrent()) return;
                metadata = nextMetadata;
                publish({ statistics, metadata: new Map(nextMetadata.map((item) => [item.statistic_id, item])), hasLoaded: true, loading: false, error: '' });
            } catch (error) {
                if (isCurrent()) publish({ loading: false, error: error instanceof Error ? error.message : String(error) });
            } finally {
                if (requestRevision === revision) inFlight = undefined;
            }
        })();
        return inFlight;
    };
    const clearTimer = () => {
        clearInterval(timer);
        timer = undefined;
    };
    const state = writable(snapshot, () => {
        active = true;
        // A retained store handle may be subscribed again after its last listener left.
        queries.set(key, store);
        const unsubscribe = haRegistryStore.subscribe((registry) => {
            const nextReady = !registry.loading && homeAssistantWebSocket.isAuthenticated();
            if (nextReady === ready) return;
            ready = nextReady;
            revision += 1;
            inFlight = undefined;
            metadata = undefined;
            clearTimer();
            if (!ready) return;
            void refresh();
            timer = setInterval(() => { void refresh(); }, (query.period === '5minute' ? 5 : 60) * 60_000);
        });
        return () => {
            active = false;
            ready = false;
            revision += 1;
            inFlight = undefined;
            clearTimer();
            unsubscribe();
            if (queries.get(key) === store) queries.delete(key);
        };
    });
    const store: StatisticsQueryStore = { subscribe: state.subscribe, refresh };
    queries.set(key, store);
    return store;
}
