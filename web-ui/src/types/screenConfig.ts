export interface IHassScreenConfigNotify {
    screens: THassScreenConfigProtocolItem[];
}
export interface IHassScreenConfigItem {
    index: number;
    title: string;
    icon: string;
    type: string;
    columns: number;
    badges?: IHassScreenConfigBadge[];
    cards?: IHassScreenConfigCard[];
}
``;

export interface IHassScreenConfigBadge {
    type: string;
    data: {
        entity: string;
        name: string;
        actionConfig: IHassScreenActionConfig;
    };
}

export type TStatisticEntityConfig = string | { entity: string; name?: string; color?: string };

export interface IHassScreenConfigCard {
    /** Web-only identity for editing and drag sorting; never sent to the device. */
    id?: string;
    type: string;
    data: {
        entity?: string;
        full_width?: boolean;
        actionConfig?: IHassScreenActionConfig;
        features?: IHassScreenConfigFeature[];
        features_position?: 'bottom' | 'inline';
        entities?: TStatisticEntityConfig[];
        title?: string;
        chart_type?: 'line' | 'bar';
        period?: '5minute' | 'hour' | 'day' | 'week' | 'month';
        /** Web-only selector value; device configuration uses days_to_show. */
        time_range?: string;
        days_to_show?: number;
        stat_types?: Array<'mean' | 'min' | 'max' | 'sum' | 'state' | 'change'>;
        min_y_axis?: number;
        max_y_axis?: number;
        unit?: string;
        collection_key?: string;
        types?: string[];
        show_only_totals?: boolean;
        [key: string]: unknown;
    };
}

export type THassScreenConfigProtocolCard = Omit<IHassScreenConfigCard, 'id'>;
export type THassScreenConfigProtocolItem = Omit<IHassScreenConfigItem, 'cards'> & {
    cards?: THassScreenConfigProtocolCard[];
};

export interface IHassScreenConfigFeature {
    type: string;
    data: {
        [key: string]: unknown;
    };
    /** Feature-specific options (for example, a slider's range or style). */
    [key: string]: unknown;
}

export type THassScreenAction = 'more-info' | 'toggle' | 'nothing';

export interface IHassScreenActionItem {
    action: THassScreenAction;
    [key: string]: unknown;
}

export interface IHassScreenActionConfig {
    tap_action?: IHassScreenActionItem;
    hold_action?: IHassScreenActionItem;
    icon_tap_action?: IHassScreenActionItem;
}
