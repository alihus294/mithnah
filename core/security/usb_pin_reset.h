// The one way to SecretsStore::resetPinFromUsb() (phase 7 rulings 76 and 132): the forgotten-PIN reset, started by app/integration only
// after the USB marker has been found and the operator has confirmed it at the wall. Never include this from remote/ or anything a phone
// can reach: test_security_usb_reset fails if any file under remote/ names it.
#pragma once

#include "common/result.h"
#include "security/secrets_store.h"

namespace mithnah::security {

class UsbPinReset {
public:
    UsbPinReset() = delete;
    /// See secrets_store.h, "forgotten-PIN reset". Main thread only.
    static common::Status run(SecretsStore& store) { return store.resetPinFromUsb(); }
};

}  // namespace mithnah::security
