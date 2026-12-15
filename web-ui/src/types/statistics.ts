export type THassStatisticsType = 'mean' | 'min' | 'max' | 'sum' | 'state' | 'change';
export type THassStatisticsPeriod = '5minute' | 'hour' | 'day' | 'week' | 'month';
export type TStatisticsChartType = 'line' | 'bar';

export interface IHassStatisticMetadata {
    statistic_id: string;
    display_unit_of_measurement?: string | null;
    statistics_unit_of_measurement?: string | null;
    unit_of_measurement?: string | null;
    unit_class?: string | null;
    mean_type?: 0 | 1 | 2;
    has_mean?: boolean;
    has_sum?: boolean;
    name?: string | null;
}

export interface IHassStatisticPoint {
    start: number | string;
    end?: number | string;
    mean?: number | null;
    min?: number | null;
    max?: number | null;
    sum?: number | null;
    state?: number | null;
    change?: number | null;
}

export type TStatisticsTimeRange = '1h' | '6h' | '12h' | '24h' | '1d' | '3d' | '7d' | '15d' | '30d' | '90d' | '1mo' | '3mo' | '6mo' | '12mo' | '1y' | '2y' | '3y';
