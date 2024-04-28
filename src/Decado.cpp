#include "plugin.hpp"
#include "components.hpp"

struct Decado : Module
{
	enum ParamId
	{
		P_RETRIG_SWITCH,
		P_TRIG_BUTTON,
		P_DELAY_A,
		P_RATE,
		P_DELAY_B,
		PARAMS_LEN
	};
	enum InputId
	{
		I_CLOCK,
		INPUTS_LEN
	};
	enum OutputId
	{
		O_TRIG,
		O_EOC,
		O_CV_DELAY,
		OUTPUTS_LEN
	};
	enum LightId
	{
		L_ERR,
		L_CYCLE,
		LIGHTS_LEN
	};

	enum Mode
	{
		INCREASE,
		DECREASE
	};

	dsp::SchmittTrigger _clockTrigger;
	dsp::SchmittTrigger _clockButton;
	dsp::PulseGenerator _eocPulse;
	dsp::PulseGenerator _outPulse;
	dsp::ClockDivider _lowPriority;
	bool _ready = false;
	bool _cycling = false;
	float _delay = 0.0f;
	float _target = 0.0f;
	float _delayA = 0.f;
	float _delayB = 0.f;
	float _rate = 0.f;
	int _lastFrame = 0.f;
	bool _error = false;
	int _mode = INCREASE;

	Decado()
	{
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configSwitch(P_RETRIG_SWITCH, 0.f, 1.f, 0.f, "Retrigger off/on");
		configParam(P_TRIG_BUTTON, 0.f, 1.f, 0.f, "Manual Trigger");
		configParam(P_DELAY_A, 0.f, 1.f, 0.f, "Delay A", " sec");
		configParam(P_RATE, 0.01f, 1.f, 0.01f, "Rate of change", " %", 0.0f, 100.f, 0.f);
		configParam(P_DELAY_B, 0.f, 1.f, 0.f, "Delay B", " sec");
		configInput(I_CLOCK, "External Tigger");
		configOutput(O_TRIG, "Trigger Out");
		configOutput(O_EOC, "End of cycle");
		configOutput(O_CV_DELAY, "CV DELAY");

		_lowPriority.setDivision(16);
	}

	void process(const ProcessArgs &args) override
	{
		// low priority stuff
		if (_lowPriority.process())
		{
			// check errors
			// if the delay minimum is bigger then the initial delay
			if (params[P_DELAY_B].getValue() >= params[P_DELAY_A].getValue())
			{
				lights[L_ERR].setBrightness(255);
			}
			else
			{
				lights[L_ERR].setBrightness(0);
			}
		}

		// clock trigger and button
		bool clock = _clockTrigger.process(inputs[I_CLOCK].getVoltage());
		bool clockbutton = _clockButton.process(params[P_TRIG_BUTTON].getValue());
		bool retrigger = params[P_RETRIG_SWITCH].getValue() == 0 ? true : false;
		if (_ready && (clock || clockbutton) && !(_cycling && retrigger))
		{
			// do stuff
			_cycling = true;
			DEBUG("Cycling Start");
			_ready = false;

			_delayA = params[P_DELAY_A].getValue();
			_delayB = params[P_DELAY_B].getValue();
			_mode = (_delayA >= _delayB) ? DECREASE : INCREASE;
			if (_mode == DECREASE)
			{
				DEBUG("Decreasing delay from %f to %f", _delayA, _delayB);
				_delay = _delayA;
				_target = _delayB;
			}
			else
			{
				DEBUG("Increase delay from %f to %f", _delayA, _delayB);
				_delay = _delayA;
				_target = _delayB;
			}
			DEBUG("Delay: %f, Target: %f", _delay, _target);
			_rate = params[P_RATE].getValue();
			_lastFrame = args.frame;
			outputs[O_TRIG].setVoltage(10.f);
			outputs[O_CV_DELAY].setVoltage(_delay);
			_outPulse.trigger(1e-3);
		}
		_ready = !_clockTrigger.isHigh();

		// check eoc
		bool eoc = _eocPulse.process(args.sampleTime);
		outputs[O_EOC].setVoltage((eoc) ? 10.f : 0.f);

		if (_cycling)
		{
			// calculate the time difference since last processing
			float delta = (args.frame - _lastFrame) / args.sampleRate;
			bool bounce = false;
			// DEBUG("Delta: %f, Delay %f", delta, _delay);
			if (delta >= _delay)
			{
				bounce = true;
				float change = _delay * _rate;
				// update _delay based on _rate and whether we're INCREASING or DECREASING
				if (_mode == INCREASE)
				{
					_delay += change;
					DEBUG("Increase: %f, %f", change, _delay);
				}
				else if (_mode == DECREASE)
				{
					_delay -= change;
					DEBUG("Decrease: %f, %f", change, _delay);
				}
			}

			if (bounce)
			{
				DEBUG("Bounce %f", _delay);
				_lastFrame = args.frame;
				outputs[O_TRIG].setVoltage(10.f);
				_outPulse.trigger(1e-3);
				outputs[O_CV_DELAY].setVoltage(_delay);
			}
			else
			{
				bool pulse = _outPulse.process(args.sampleTime);
				outputs[O_TRIG].setVoltage((pulse) ? 10.f : 0.f);
			}

			// If delay reaches target, end cycle
			if ((_mode == INCREASE && (_delay >= _target)) || (_mode == DECREASE && (_delay <= _target)))
			{
				_cycling = false;
				DEBUG("Cycling end, %f, %f", _delay, _target);
				outputs[O_EOC].setVoltage(10.f);
				outputs[O_CV_DELAY].setVoltage(0.f);
				_eocPulse.trigger(1e-3);
			}
			else
			{
				outputs[O_EOC].setVoltage(0.f);
				outputs[O_CV_DELAY].setVoltage(_delay);
			}
		}
	}
};

struct DecadoWidget : ModuleWidget
{
	DecadoWidget(Decado *module)
	{
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Decado.svg")));
		float sy = 10;
		float sx = 10;
		float xOffset = 5;
		float yOffset = 15;
		float y = yOffset;
		float x = xOffset;

		addInput(createInputCentered<CoffeeInputPortButton>(mm2px(Vec(x, y)), module, Decado::I_CLOCK));
		addParam(createParamCentered<CoffeeTinyButton>(mm2px(Vec(x + 3.5, y - 3.5)), module, Decado::P_TRIG_BUTTON));
		y += sy;
		addParam(createParamCentered<CoffeeSwitch2PosHori>(mm2px(Vec(x, y)), module, Decado::P_RETRIG_SWITCH));
		y += sy;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Decado::P_DELAY_A));
		y += sy;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Decado::P_RATE));
		y += sy;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Decado::P_DELAY_B));
		addChild(createLightCentered<SmallLight<RedLight> >(mm2px(Vec(x + 3.5, y + 4)), module, Decado::L_ERR));
		y += sy;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Decado::O_EOC));
		y += sy;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Decado::O_TRIG));
		y += sy;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Decado::O_CV_DELAY));
	}
};

Model *modelDecado = createModel<Decado, DecadoWidget>("Decado");