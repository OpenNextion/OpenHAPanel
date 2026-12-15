import { homeAssistantWebSocket } from '@/wsForHA';
import type { IHassResultMessage } from '@/wsForHA';
import type { IHassStatisticMetadata, IHassStatisticPoint, TStatisticsTimeRange, THassStatisticsPeriod, THassStatisticsType } from '@/types/statistics';
import { getDefaultStatisticsTimeRange, getStatisticsDaysToShow, resolveStatisticsTimeRange } from '@/utils/statisticsTimeRange';

/** Ordinary statistics cards query configured days plus HA's extra hour. */
export function getStatisticsRangeBounds(range: TStatisticsTimeRange | number, end = new Date()) {
    const days = getStatisticsDaysToShow(typeof range === 'number' ? { days_to_show: range } : { time_range: range });
    return { start: new Date(end.getTime() - (days * 24 + 1) * 3_600_000), end };
}

function resultOrThrow<T>(response: IHassResultMessage<T>, message: string): T {
    if (response.success === false || response.result === undefined) {
        const error = response.error as { message?: string } | undefined;
        throw new Error(error?.message || message);
    }
    return response.result;
}

export async function getHassStatisticMetadata(): Promise<IHassStatisticMetadata[]> {
    const response = await homeAssistantWebSocket.sendForReply<IHassStatisticMetadata[]>({ type: 'recorder/list_statistic_ids' });
    return resultOrThrow(response, 'Failed to load Home Assistant statistic metadata');
}

export async function getHassStatistics(
    statisticIds: string[],
    period: THassStatisticsPeriod,
    timeRange: TStatisticsTimeRange | number,
    types: THassStatisticsType[],
    unit?: string,
    knownMetadata?: readonly IHassStatisticMetadata[],
): Promise<Record<string, IHassStatisticPoint[]>> {
    if (!statisticIds.length) return {};
    const end = new Date();
    let resolvedUnitClass: string | null | undefined;
    if (unit) {
        const metadata = knownMetadata ?? await getHassStatisticMetadata();
        resolvedUnitClass = metadata.find((item) => item.statistic_id === statisticIds[0])?.unit_class;
    }
    const units = unit && resolvedUnitClass ? { [resolvedUnitClass]: unit } : undefined;
    const { start } = getStatisticsRangeBounds(timeRange, end);
    const response = await homeAssistantWebSocket.sendForReply<Record<string, IHassStatisticPoint[]>>({
        type: 'recorder/statistics_during_period',
        start_time: start.toISOString(),
        // HA's ordinary statistics cards leave the end open for available data.
        statistic_ids: statisticIds,
        period,
        types,
        ...(units ? { units } : {}),
    });
    return resultOrThrow(response, 'Failed to load Home Assistant statistics');
}

export function getStatisticsTimeRangeValue(value: unknown, daysToShow?: unknown, period?: THassStatisticsPeriod): TStatisticsTimeRange {
    return resolveStatisticsTimeRange({ time_range: value, days_to_show: daysToShow, period }) ?? getDefaultStatisticsTimeRange(period);
}

