#include "app/views/timer_view.hpp"

namespace {

TimerView::Tab shown_tab{TimerView::Tab::Timer};

}

namespace TimerView {

void select(Tab tab) {
	shown_tab = tab;
}

Tab get_tab() {
	return shown_tab;
}

void start(Object::Context&, Object::Handle, const Fonts&) {}

void stop() {}

}
