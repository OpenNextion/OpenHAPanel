import type { IHassStatisticMetadata, THassStatisticsType } from '@/types/statistics';

export const STATISTIC_TYPES: THassStatisticsType[] = ['mean', 'min', 'max', 'sum', 'state', 'change'];

/** Recorder metadata is authoritative; state_class is a fallback while it loads. */
export function getSupportedStatisticTypes(
    metadata?: IHassStatisticMetadata,
    state?: { attributes?: Record<string, unknown> },
): THassStatisticsType[] {
    const stateClass = state?.attributes?.state_class;
    const hasMean = metadata
        ? metadata.mean_type === undefined ? metadata.has_mean === true : metadata.mean_type !== 0
        : stateClass === 'measurement';
    const hasSum = metadata ? metadata.has_sum === true : stateClass === 'total' || stateClass === 'total_increasing';
    return STATISTIC_TYPES.filter((type) => ['mean', 'min', 'max'].includes(type) ? hasMean : hasSum);
}

/** Suggestions can select fewer defaults than the editor's supported types. */
export function getStatisticsSuggestionTypes(
    presetId: string,
    metadata?: IHassStatisticMetadata,
    state?: { attributes?: Record<string, unknown> },
): THassStatisticsType[] {
    const supported = getSupportedStatisticTypes(metadata, state);
    if (presetId.startsWith('metered-')) return supported.filter((type) => type === 'change');
    return presetId === 'measurement-24h' ? supported.filter((type) => type === 'mean') : supported;
}
