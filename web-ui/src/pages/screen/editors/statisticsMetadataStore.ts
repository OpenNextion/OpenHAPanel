import { derived, writable } from 'svelte/store';
import { getHassStatisticMetadata } from '@/services/hassStatistics';
import { haRegistryStore } from '@/stores/haRegistry';
import { homeAssistantStore } from '@/stores/homeassistant';
import { homeAssistantWebSocket } from '@/wsForHA';
import type { StatisticsMetadata } from './statisticsEditorModel';

interface MetadataState {
    metadata: StatisticsMetadata | null;
    loading: boolean;
    error: string;
}

const RETRY_DELAYS = [1000, 3000];

/** Editor-scoped metadata; state readings never invalidate a successful snapshot. */
export function createStatisticsMetadataStore() {
    let snapshot: MetadataState = { metadata: null, loading: false, error: '' };
    let active = false;
    let ready = false;
    let revision = 0;
    let retryCount = 0;
    let inFlight: Promise<void> | undefined;
    let refreshPending = false;
    let retryTimer: ReturnType<typeof setTimeout> | undefined;
    let refreshTimer: ReturnType<typeof setTimeout> | undefined;
    const publish = (patch: Partial<MetadataState>) => {
        snapshot = { ...snapshot, ...patch };
        state.set(snapshot);
    };
    const invalidate = () => {
        revision++;
        inFlight = undefined;
        refreshPending = false;
        clearTimeout(retryTimer);
        clearTimeout(refreshTimer);
    };
    const load = (): Promise<void> => {
        if (!active || !ready || !homeAssistantWebSocket.isAuthenticated()) return Promise.resolve();
        if (inFlight) { refreshPending = true; return inFlight; }
        clearTimeout(retryTimer);
        const request = ++revision;
        const isCurrent = () => active && ready && request === revision;
        publish({ loading: true });
        inFlight = (async () => {
            try {
                const result = await getHassStatisticMetadata();
                if (!isCurrent()) return;
                retryCount = 0;
                publish({ metadata: new Map(result.map((meta) => [meta.statistic_id, meta])), loading: false, error: '' });
            } catch (error) {
                if (!isCurrent()) return;
                const delay = RETRY_DELAYS[retryCount++];
                publish({ loading: false, error: delay === undefined ? error instanceof Error ? error.message : String(error) : '' });
                if (delay !== undefined) retryTimer = setTimeout(() => { void load(); }, delay);
            } finally {
                if (request === revision) {
                    inFlight = undefined;
                    if (refreshPending) {
                        refreshPending = false;
                        clearTimeout(retryTimer);
                        retryCount = 0;
                        void load();
                    }
                }
            }
        })();
        return inFlight;
    };
    const state = writable(snapshot, () => {
        active = true;
        let connectionKey = '';
        let entities: unknown;
        const context = derived([homeAssistantStore, haRegistryStore], ([ha, registry]) => {
            const info = ha.connectionInfo;
            const url = info?.hassUrl?.trim();
            const token = info?.longLivedToken?.trim();
            return {
                key: info?.enabled && url && token ? JSON.stringify([url, token]) : '',
                ready: !registry.loading && !registry.error && homeAssistantWebSocket.isAuthenticated(),
                entities: registry.entities,
            };
        });
        const unsubscribe = context.subscribe((next) => {
            if (next.key !== connectionKey) {
                invalidate();
                connectionKey = next.key;
                ready = false;
                entities = undefined;
                publish({ metadata: null, loading: false, error: '' });
            }
            if (!connectionKey || !next.ready) {
                if (ready) { invalidate(); publish({ loading: false }); }
                ready = false;
                return;
            }
            const wasReady = ready;
            const changed = entities !== next.entities;
            ready = true;
            entities = next.entities;
            if (!wasReady) {
                retryCount = 0;
                void load();
            } else if (changed) {
                clearTimeout(refreshTimer);
                refreshTimer = setTimeout(() => { retryCount = 0; void load(); }, 300);
            }
        });
        return () => {
            active = false;
            ready = false;
            invalidate();
            unsubscribe();
            publish({ metadata: null, loading: false, error: '' });
        };
    });
    return { subscribe: state.subscribe };
}
