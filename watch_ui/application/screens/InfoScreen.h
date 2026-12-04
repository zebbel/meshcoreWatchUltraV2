#pragma once

#include "Screen.h"

namespace watch_ui::application {
    class InfoScreen : public Screen {
    public:
        void init() override;
        void on_enter() override;
        void on_wake() override;
        bool on_event(const UIEvent &event) override;
        void on_timer(TimerId id) override;

    private:
        void refresh() const;
    };
}
