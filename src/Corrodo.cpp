#include "plugin.hpp"
#include "components.hpp"

#define NUM_STEPS 8
#define NUM_SEQS 2

struct Corrodo : Module
{
	enum ParamId
	{
		P_TRIGBUTTON,
		P_RESETBUTTON,
		P_CORRODOBUTTON,
		P_STEPSELECT,
		ENUMS(P_VOCT1, NUM_STEPS *NUM_SEQS),
		ENUMS(P_VOCT2, NUM_STEPS *NUM_SEQS),
		ENUMS(P_CORRODO, NUM_SEQS),
		ENUMS(P_FOCUS, NUM_SEQS),
		ENUMS(P_SPREAD, NUM_SEQS),
		PARAMS_LEN
	};
	enum InputId
	{
		I_CLOCK,
		I_RESET,
		I_CORRODOTRIGGER,
		I_STEPSELECT,
		ENUMS(I_CORRODO, NUM_SEQS),
		INPUTS_LEN
	};
	enum OutputId
	{
		O_CV1,
		OUTPUTS_LEN
	};
	enum LightId
	{
		ENUMS(L_STEP, NUM_STEPS *NUM_SEQS),
		ENUMS(L_STEPIND, NUM_STEPS *NUM_SEQS),
		L_ERRSTEPS,
		LIGHTS_LEN
	};

	dsp::ClockDivider _lowPriority;
	dsp::BooleanTrigger _resetButton;
	dsp::SchmittTrigger _resetTrigger;
	dsp::BooleanTrigger _clockButton;
	dsp::SchmittTrigger _clockTrigger;
	dsp::BooleanTrigger _corrodoButton;
	dsp::SchmittTrigger _corrodoTrigger;
	bool _ready = true;
	int _currentSeq = 0;
	int _lastSeq = -1;
	int _currentStep = 0;
	int _lastStep = -1;
	int _num_steps = -1;
	int _last_num_steps = -1;
	float _menu_stepInputScales[3] = {1.f, 8.f, 10.f};
	int _menu_stepInputScale = 0;

	Corrodo()
	{
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configButton(P_TRIGBUTTON, "Manual trigger");
		configButton(P_RESETBUTTON, "Reset");
		configButton(P_CORRODOBUTTON, "Corrodo");
		configParam(P_STEPSELECT, 1.f, NUM_STEPS, NUM_STEPS, "Steps");
		paramQuantities[P_STEPSELECT]->snapEnabled = true;
		configInput(I_CLOCK, "Clock");
		configInput(I_RESET, "Reset");
		configInput(I_CORRODO, "Corrodo");
		configOutput(O_CV1, "");

		for (int j = 0; j < NUM_SEQS; j++)
		{
			for (int i = 0; i < NUM_STEPS; i++)
			{
				configParam(P_CORRODO + j, -0.f, 1.f, 0.5f, string::f("Seq %d Corrodo %d", j + 1, i + 1));
				configParam(P_FOCUS + j, -0.f, 1.f, 0.5f, string::f("Seq %d Focus %d", j + 1, i + 1));
				configParam(P_SPREAD + j, -0.f, 1.f, 1.0f, string::f("Seq %d Spread %d", j + 1, i + 1));

				int k = (j * NUM_STEPS) + i;
				DEBUG("element %d,%d,%d", j, i, k);
				configParam(P_VOCT1 + k, 0.f, 1.f, 0.f, string::f("Seq %d Note %d", j + 1, i + 1));
				configParam(P_VOCT2 + k, -10.f, 10.f, 0.0f, string::f("Seq %d Oct %d", j + 1, i + 1));
				paramQuantities[P_VOCT2 + k]->snapEnabled = true;
			}
		}
		_lowPriority.setDivision(32);
	}

	void applyCorrosion()
	{

		for (int j = 1; j < NUM_SEQS; j++)
		{
			float spread = params[P_SPREAD + j].getValue() * 10;
			float focus = params[P_FOCUS + j].getValue();
			float amount = params[P_CORRODO + j].getValue();
			std::vector<double> yValues = normalDistribution(_num_steps, _num_steps, focus, spread);
			for (int i = 0; i < NUM_STEPS; i++)
			{
				int k=(j*NUM_STEPS) + i;
				float v=yValues[i];
				//get the original values SEQ0
				float voct1 = params[P_VOCT1 + i].getValue(); //notes
				float voct2 = params[P_VOCT2 + i].getValue(); //octave

				float r = random::normal();

				// calculate the new value 
				float newV=voct2+voct1+(v*amount);

				//split to octave and note 
				float new_voct2=int(newV);
				float new_voct1=newV-voct2;
				//DEBUG("%f %f, %f %f",voct2,voct1, new_voct2,new_voct1);

				//quantise the note to semitone
				float semi=1.0f/12.f;
				float remainder = fmod(new_voct1, semi);
				DEBUG("%f, %f", remainder, semi);
				if (remainder >= semi / 2) {
					new_voct1 = new_voct1 - remainder + semi;
				} else {
					new_voct1 = new_voct1 - remainder;
				}

				if(abs(voct1-new_voct1)>=semi || abs(voct2-new_voct2)>=semi) {
						DEBUG("%f %f, %f %f",voct2,voct1, new_voct2,new_voct1);

					lights[L_STEPIND+k].setBrightness(1.0);
				} else {
					lights[L_STEPIND+k].setBrightness(0.0);
				}
				
				params[P_VOCT1 + k].setValue(new_voct1);
				params[P_VOCT2 + k].setValue(new_voct2);
				DEBUG("%d, %d, %d, %f", j, i, k, v);
			}
			DEBUG("end");
		}
	}

	std::vector<double> normalDistribution(double range, int numElements, double peak, double sigma)
	{
		// Calculate the step size
		//double step = 2 * range / numElements;

		// Calculate the mean
		double mu = (range / numElements) * (peak * numElements - numElements / 2.0);

		//DEBUG("%f %f", step, mu);

		// Calculate the scaling factor
		double scalingFactor = 1.0 / (sigma * std::sqrt(2 * M_PI));

		// Create a vector to store the y values
		std::vector<double> yValues;

		// Calculate the y values
		//for (double x = -range; x <= range; x += step)
		for (double x = -range/2; x <= range/2; x += 1)
		{
			double y = scalingFactor * std::exp(-0.5 * std::pow((x - mu) / sigma, 2));
			yValues.push_back(y);
		}

		return yValues;
	}

	double normalDistribution(double x, double range, double mu, double sigma)
	{
		// Calculate the scaling factor
		double scalingFactor = 1.0 / (sigma * std::sqrt(2 * M_PI));

		// Calculate the y value
		double y = scalingFactor * std::exp(-0.5 * std::pow((x - mu) / sigma, 2));

		return y;
	}

	float calculateCorrosion(int steps, float focus, double spread, float x)
	{
		// DEBUG("%d, %f, %f, %d", steps, focus,spread, x);
		double mu = (focus * steps) - steps / 2;
		double sigma = steps / spread;
		double x2 = x - mu;
		DEBUG("mu=%f x1 %f, x2 %f", mu, x, x2);
		return gaussian(x2, mu, sigma);
	}

	float gaussian(double x, double mu, double sigma)
	{
		double a = 1 / (sigma * sqrt(2 * M_PI));
		double b = -((x - mu) * (x - mu)) / (2 * sigma * sigma);
		double c = exp(b);
		return c;
	}

	void process(const ProcessArgs &args) override
	{
		if (_lowPriority.process())
		{
			// check if input is being used for step num
			if (inputs[I_STEPSELECT].isConnected())
			{
				_num_steps = rescale(inputs[I_STEPSELECT].getVoltage(), 0.f, _menu_stepInputScales[_menu_stepInputScale], 0, NUM_STEPS);
				if (_num_steps < 1 || _num_steps > NUM_STEPS)
				{
					lights[L_ERRSTEPS].setBrightness(1.0f);
					_num_steps = clamp(_num_steps, 1, NUM_STEPS);
				}
				else
				{
					lights[L_ERRSTEPS].setBrightness(0.0f);
				}
			}
			else
			{
				_num_steps = params[P_STEPSELECT].getValue();
			}

			if (_num_steps != _last_num_steps)
			{
				_currentStep = 0;
				_lastStep = 0;
				_last_num_steps = _num_steps;
				for (int i = 0; i < NUM_STEPS * NUM_SEQS; i++)
				{
					lights[L_STEP + i].setBrightness(0.f);
				}
			}
		}
		// corrodo trigger and button
		bool corrodo = _corrodoTrigger.process(inputs[I_CORRODOTRIGGER].getVoltage());
		bool corrodobutton = _corrodoButton.process(params[P_CORRODOBUTTON].getValue());
		if (corrodo || corrodobutton)
		{
			applyCorrosion();
		} // end reset

		// reset trigger and button
		bool reset = _resetTrigger.process(inputs[I_RESET].getVoltage());
		bool resetbutton = _resetButton.process(params[P_RESETBUTTON].getValue());
		if (_ready && (reset || resetbutton))
		{
			// Reset();
		} // end reset

		// clock trigger and button
		bool clock = _clockTrigger.process(inputs[I_CLOCK].getVoltage());
		bool clockbutton = _clockButton.process(params[P_TRIGBUTTON].getValue());
		if (_ready && (clock || clockbutton))
		{
			_lastStep = _currentStep;
			_lastSeq = _currentSeq;
			// turn off lights
			for (int i = 0; i < NUM_STEPS * NUM_SEQS; i++)
			{
				lights[L_STEP + i].setBrightness(0.f);
			}

			_currentStep += 1;
			if (_currentStep > _num_steps - 1)
			{
				_currentStep = 0;
				_currentSeq += 1;
				if (_currentSeq > NUM_SEQS - 1)
				{
					_currentSeq = 0;
				}
			}
			// turn on current step light
			int i = _currentStep + (_currentSeq * NUM_STEPS);
			// DEBUG("lights %d,%d,%d",_currentSeq, _currentStep, i);
			lights[L_STEP + i].setBrightness(1.f);
			_ready = false;
		}
		_ready = !_clockTrigger.isHigh();
	}
};

struct CorrodoWidget : ModuleWidget
{
	CorrodoWidget(Corrodo *module)
	{
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Corrodo.svg")));

		float sy = 10;
		float sx = 10;
		float yOffset = 15;
		float xOffset = sx / 2;

		float y = yOffset + sy * 1;
		float x = xOffset;
		// clock trig input and button
		addInput(createInputCentered<CoffeeInputPortButton>(mm2px(Vec(x, y)), module, Corrodo::I_CLOCK));
		addParam(createParamCentered<CoffeeTinyButton>(mm2px(Vec(x + 3.5, y - 3.5)), module, Corrodo::P_TRIGBUTTON));

		// reset trig and button
		// x += sx;
		y += sy;
		addInput(createInputCentered<CoffeeInputPortButton>(mm2px(Vec(x, y)), module, Corrodo::I_RESET));
		addParam(createParamCentered<CoffeeTinyButton>(mm2px(Vec(x + 3.5, y - 3.5)), module, Corrodo::P_RESETBUTTON));

		// Corrodo input trigger
		y += sy;
		addInput(createInputCentered<CoffeeInputPortButton>(mm2px(Vec(x, y)), module, Corrodo::I_CORRODO));
		addParam(createParamCentered<CoffeeTinyButton>(mm2px(Vec(x + 3.5, y - 3.5)), module, Corrodo::P_CORRODOBUTTON));

		// steps switch, input and indicator
		y += sy;
		addInput(createInputCentered<CoffeeInputPortIndicator>(mm2px(Vec(x, y)), module, Corrodo::I_STEPSELECT));
		addChild(createLightCentered<SmallLight<RedLight> >(mm2px(Vec(x + 3.5, y + 3.5)), module, Corrodo::L_ERRSTEPS));

		y += sy;
		// num steps stepped knob
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Corrodo::P_STEPSELECT));

		sx = 12;
		for (int j = 0; j < NUM_SEQS; j++)
		{
			x = xOffset + (sx * j) + sx + sx;
			y = yOffset + (sy * 0) + sy;
			// corrodo
			if (j > 0)
			{ // not for the first sequence
				addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Corrodo::P_CORRODO + j));
				addParam(createParamCentered<CoffeeKnob4mm>(mm2px(Vec(x - 2.5, y - 4)), module, Corrodo::P_FOCUS + j));
				addParam(createParamCentered<CoffeeKnob4mm>(mm2px(Vec(x + 2.5, y - 4)), module, Corrodo::P_SPREAD + j));
			}

			for (int i = 0; i < NUM_STEPS; i++)
			{
				int k = (j * NUM_STEPS) + i;
				y = yOffset + (sy * i) + sy + sy;
				// lights
				addChild(createLightCentered<SmallLight<OrangeLight> >(mm2px(Vec(x - 2.5, y - 1.5)), module, Corrodo::L_STEP + k));
				addChild(createLightCentered<TinyLight<WhiteLight> >(mm2px(Vec(x +5.5, y )), module, Corrodo::L_STEPIND + k));

				// voct1
				addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x + 2, y)), module, Corrodo::P_VOCT1 + k));
				// voct2
				addParam(createParamCentered<CoffeeKnob4mm>(mm2px(Vec(x - 2.5, y + 3)), module, Corrodo::P_VOCT2 + k));
			}
		}
	}
	void appendContextMenu(Menu *menu) override
	{
		Corrodo *module = dynamic_cast<Corrodo *>(this->module);
		assert(module);
		menu->addChild(new MenuSeparator());

		menu->addChild(createSubmenuItem("Step Input Scale", "", [=](Menu *menu)
										 {
			Menu* ScaleMenu = new Menu();
			ScaleMenu->addChild(createMenuItem("0.0 to 1.0", CHECKMARK(module->_menu_stepInputScale == 0), [module]() { module->_menu_stepInputScale = 0; }));
			ScaleMenu->addChild(createMenuItem("0.0 to 8.0", CHECKMARK(module->_menu_stepInputScale == 1), [module]() { module->_menu_stepInputScale = 1; }));
			ScaleMenu->addChild(createMenuItem("0.0 to 10.0", CHECKMARK(module->_menu_stepInputScale == 2), [module]() { module->_menu_stepInputScale = 2; }));
			menu->addChild(ScaleMenu); }));
	};
};

Model *modelCorrodo = createModel<Corrodo, CorrodoWidget>("Corrodo");