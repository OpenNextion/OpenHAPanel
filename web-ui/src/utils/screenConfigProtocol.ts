import { cloneDeep } from 'lodash-es';
import type { IHassScreenConfigItem, THassScreenConfigProtocolItem } from '@/types/screenConfig';
import { getStatisticsDaysToShow } from './statisticsTimeRange';

/** Strip Web-only fields and convert statistics ranges at the device boundary. */
export function toScreenConfigProtocol(screens: IHassScreenConfigItem[]): THassScreenConfigProtocolItem[] {
    return cloneDeep(screens.map((screen) => ({
        ...screen,
        ...(screen.cards === undefined ? {} : {
            cards: screen.cards.map(({ id: _webId, ...card }) => {
                if (card.type !== 'statistics-graph') return card;
                const { time_range: _webTimeRange, ...data } = card.data;
                return { ...card, data: { ...data, days_to_show: getStatisticsDaysToShow(card.data) } };
            }),
        }),
    })));
}
