import type { EnvironmentProviders, Provider } from '@angular/core';
import { inject, makeEnvironmentProviders } from '@angular/core';

import type { AfrMaskOptions } from './afr-mask.config';
import { AFR_MASK_CONFIG, INITIAL_CONFIG, initialConfig, NEW_CONFIG } from './afr-mask.config';
import { AfrMaskService } from './afr-mask.service';

/**
 * @internal
 */
function _configFactory(): AfrMaskOptions {
    const initConfig = inject<AfrMaskOptions>(INITIAL_CONFIG);
    const configValue = inject<AfrMaskOptions | (() => AfrMaskOptions)>(NEW_CONFIG);

    return configValue instanceof Function
        ? { ...initConfig, ...configValue() }
        : { ...initConfig, ...configValue };
}

export function provideAfrMask(configValue?: AfrMaskOptions | (() => AfrMaskOptions)): Provider[] {
    return [
        {
            provide: NEW_CONFIG,
            useValue: configValue,
        },
        {
            provide: INITIAL_CONFIG,
            useValue: initialConfig,
        },
        {
            provide: AFR_MASK_CONFIG,
            useFactory: _configFactory,
        },
        AfrMaskService,
    ];
}

export function provideEnvironmentAfrMask(
    configValue?: AfrMaskOptions | (() => AfrMaskOptions)
): EnvironmentProviders {
    return makeEnvironmentProviders(provideAfrMask(configValue));
}
