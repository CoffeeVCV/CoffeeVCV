#include "plugin.hpp"
#include "components.hpp"

#define NUM_POINTS 5
#define NUM_ALGOS 8

struct Spline : Module
{
	enum ParamId
	{
		ENUMS(P_X, NUM_POINTS),
		ENUMS(P_Y, NUM_POINTS),
		P_ALGO,
		P_TENSION,
		P_RES,
		PARAMS_LEN
	};
	enum InputId
	{
		I_CV,
		ENUMS(I_PCV, NUM_POINTS),
		INPUTS_LEN
	};
	enum OutputId
	{
		O_CV,
		OUTPUTS_LEN
	};
	enum LightId
	{
		LIGHTS_LEN
	};

	dsp::ClockDivider cv_priority;
	float _x[NUM_POINTS];
	float _y[NUM_POINTS];
	float _xold[NUM_POINTS];
	float _yold[NUM_POINTS];
	std::vector<float> _xpos;
	std::vector<float> _ypos;
	int _algo = -1;
	float _tension = 0;
	float _res = 0;
	float _resMax = 100;
	float _resMin = 8;
	bool _render = false;
	std::string _algoName[NUM_ALGOS]={"1","2","3","4","5","6","7"};
	float _cvScale=10.0f;

	Spline()
	{
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configParam(P_TENSION, 0.f, 1, 0.f, string::f("Tension"));
		configParam(P_RES, 0.f, 1, 0.f, string::f("Resolution"));
		configParam(P_ALGO, 0.f, NUM_ALGOS - 1, 0.f, string::f("Algorythm"));
		paramQuantities[P_ALGO]->snapEnabled = true;
		configInput(I_CV, "");
		configOutput(O_CV, "");
		for (int i = 0; i < NUM_POINTS; i++)
		{
			float x = (1.0 / (NUM_POINTS - 1)) * i;
			configParam(P_X + i, 0.0, 1.0, x, "x");
			configParam(P_Y + i, 0.0, 1.0, 0.5, "y");
			configInput(I_PCV + i, "");
		}
		cv_priority.setDivision(16);
		_ypos.resize(NUM_POINTS);
		_xpos.resize(NUM_POINTS);
		_render = true;
	}

	/**
	 * @brief Function that calculates the weighted average between two values v1 and v2, weighted by tension parameter
	 * @author Assistant (written by OpenAI)
	 * @param v1 - first value
	 * @param v2 - second value
	 * @param tension - weighting parameter
	 * @returns - weighted average of the two values
	 */
	float weighted_average(float v1, float v2, float tension)
	{
		// clamp tension between 0 and 1
		tension = std::min(1.0f, std::max(0.0f, tension));
		return (1.0f - tension) * v1 + tension * v2;
	}

	/**
	 * @brief Function that returns the y value of a stepped version of the Catmull-Rom curve
	 * @author Assistant (written by OpenAI)
	 * @param xValues - vector of x values of the control points
	 * @param yValues - vector of y values of the control points
	 * @param x - x position to calculate the y value for
	 * @param step_size - size of the steps for the quantized curve
	 * @returns y value of a stepped version of the Catmull-Rom curve
	 */
	float getYValueAtXSteppedCatmullRomSpline(const std::vector<float> &xValues,
											  const std::vector<float> &yValues,
											  float x,
											  float tension,
											  float step_size,
											  std::function<float(const std::vector<float> &, const std::vector<float> &, float, float)> catmull_rom)
	{
		float catmull_value = catmull_rom(xValues, yValues, x, tension);
		return step_size * round(catmull_value / step_size);
	}

	// Function that returns the y value of a Cardinal spline at a given x position
	float getYValueAtXCardinal(const std::vector<float> &xValues,
							   const std::vector<float> &yValues,
							   float x,
							   float tension)
	{
		// Make sure that the vectors have the same size
		if (xValues.size() != yValues.size())
		{
			throw std::invalid_argument("xValues and yValues vectors must have the same size");
		}

		// Number of control points
		int n = xValues.size();
		// Find the index of the control point before and after x
		int i = 0;
		while (i < n - 1 && xValues[i + 1] <= x)
		{
			i++;
		}

		// if x is before the first point or after the last point return the extreme value
		if (i == 0)
			return yValues[0];
		if (i == n - 1)
			return yValues[n - 1];

		// control points for this segment
		float p0x = xValues[i - 1], p1x = xValues[i], p2x = xValues[i + 1], p3x = xValues[i + 2];
		float p0y = yValues[i - 1], p1y = yValues[i], p2y = yValues[i + 1], p3y = yValues[i + 2];

		// Calculate the Cardinal spline parameter t
		float t = (x - xValues[i]) / (xValues[i + 1] - xValues[i]);
		// You can adjust the tension to modify the curve shape
		float t2 = t * t;
		float t3 = t2 * t;
		//  Cardinal spline formula for connecting the points
		float y = (p1y * (1 + tension) + p2y * (1 - tension) +
				   (p2y - p0y) * tension * t + (p3y - p1y) * tension * t2) *
					  (1.0f - t) +
				  p1y * t;
		return y;
	}

	/**
	 * @brief Function that returns the y value of a Catmull-Rom spline at a given x position with a tension parameter
	 * @author Assistant (written by OpenAI)
	 * @param xValues - vector of x values of the control points
	 * @param yValues - vector of y values of the control points
	 * @param x - x position to calculate the y value for
	 * @param tension - tension parameter for the spline (can change the shape of the curve)
	 * @returns y value of the Catmull-Rom spline at the given x position
	 */
	float getYValueAtXcatmullRomSpline(const std::vector<float> &xValues,
									   const std::vector<float> &yValues,
									   float x,
									   float tension)
	{
		// Make sure that the vectors have the same size
		if (xValues.size() != yValues.size())
		{
			throw std::invalid_argument("xValues and yValues vectors must have the same size");
		}

		// Number of control points
		int n = xValues.size();
		// Find the index of the control point before and after x
		int i = 0;
		while (i < n - 1 && xValues[i + 1] <= x)
		{
			i++;
		}
		// If x is before the first point or after the last point return the extreme value
		if (i == 0)
			return yValues[0];
		if (i == n - 1)
			return yValues[n - 1];

		// Tension parameter
		float t = tension;

		// Control points for this segment
		float p0x = xValues[i - 1], p1x = xValues[i], p2x = xValues[i + 1], p3x = xValues[i + 2];
		float p0y = yValues[i - 1], p1y = yValues[i], p2y = yValues[i + 1], p3y = yValues[i + 2];

		// Calculate the position t, where the x belong in the segment [p1x,p2x]
		t = (x - p1x) / (p2x - p1x);
		// Calculate the Catmull-Rom equation
		float y = 0.5 * ((2 * p1y) + (-p0y + p2y) * t + (2 * p0y - 5 * p1y + 4 * p2y - p3y) * t * t + (-p0y + 3 * p1y - 3 * p2y + p3y) * t * t * t);

		return y;
	}

	float getYValueAtXcatmullRomSpline3(const std::vector<float> &xValues,
										const std::vector<float> &yValues,
										float x,
										float tension)
	{
		int n = xValues.size();
		if (n < 4)
		{
			// Not enough control points
			return 0.0f;
		}

		// Find the index of the control point just before x
		int i = 0;
		while (i < n - 1 && xValues[i + 1] <= x)
		{
			i++;
		}

		// Calculate the Catmull-Rom coefficients
		float t = (x - xValues[i]) / (xValues[i + 1] - xValues[i]);
		float t2 = t * t;
		float t3 = t2 * t;
		float h1 = (1 - t) * (1 - t) * (1 + tension) * (1 + tension) / 2;
		float h2 = (1 - t) * (1 - t) * (1 - tension) * (1 - tension) / 2;
		float h3 = t * t * (1 + tension) * (1 + tension) / 2;
		float h4 = t * t * (1 - tension) * (1 - tension) / 2;

		// Return the y value at x
		return yValues[i] * h1 + yValues[i + 1] * h2 +
			   (yValues[i + 2] - yValues[i]) * tension * h3 +
			   (yValues[i + 3] - yValues[i + 1]) * tension * h4;
	}

	// Function that returns the y value of a Catmull-Rom spline at a given x position
	float getYValueAtXcatmullRomSpline1(const std::vector<float> &xValues, const std::vector<float> &yValues, float x, float tension)
	{
		// Make sure that the vectors have the same size
		if (xValues.size() != yValues.size())
		{
			throw std::invalid_argument("xValues and yValues vectors must have the same size");
		}
		// Number of control points
		int n = xValues.size();
		// Find the index of the control point before and after x
		int i = 0;
		while (i < n - 1 && xValues[i + 1] <= x)
		{
			i++;
		}

		// Calculate the Catmull-Rom parameter t
		float t = (x - xValues[i]) / (xValues[i + 1] - xValues[i]);

		// Calculate the y value using the Catmull-Rom equation
		float y = 0.5f * (2 * yValues[i] +
						  t * (-yValues[i - 1] + yValues[i + 1]) +
						  t * t * (2 * yValues[i - 1] - 5 * yValues[i] + 4 * yValues[i + 1] - yValues[i + 2]) +
						  t * t * t * (-yValues[i - 1] + 3 * yValues[i] - 3 * yValues[i + 1] + yValues[i + 2]));

		//Calculate the Catmull-Rom coefficients
		// float h0 = (2 * yValues[i])*tension;
		// float h1 = (-yValues[i - 1] + yValues[i + 1])*tension;
		// float h2 = (2 * yValues[i - 1] - 5 * yValues[i] + 4 * yValues[i + 1] - yValues[i + 2])*tension;
		// float h3 = (-yValues[i - 1] + 3 * yValues[i] - 3 * yValues[i + 1] + yValues[i + 2])*tension;

		// float h0 = (1-t)*(1-t)*(1+tension)*(1+tension)/2;
		// float h1 = (1-t)*(1-t)*(1-tension)*(1-tension)/2;
		// float h2 = t*t*(1+tension)*(1+tension)/2;
		// float h3 = t*t*t*(1-tension)*(1-tension)/2;

		// Calculate the y value using the Catmull-Rom equation
		//float y = 0.5f * (h0 + t * h1 + t * t * h2 + t * t * t * h3);

		return y;
	}

	float getYValueAtXBezierCasteljau(const std::vector<float> &xValues, const std::vector<float> &yValues, float x)
	{
		// Make sure that the vectors have the same size
		if (xValues.size() != yValues.size())
		{
			throw std::invalid_argument("xValues and yValues vectors must have the same size");
		}

		// Number of control points
		int n = xValues.size();

		// Find the index of the control point before and after x
		int i = 0;
		while (i < n - 1 && xValues[i + 1] <= x)
		{
			i++;
		}

		// Initialize the Bezier curve with the control points
		std::vector<std::pair<float, float>> bezierCurve;
		for (int j = i - 1; j <= i + 2; j++)
		{
			bezierCurve.push_back(std::make_pair(xValues[j], yValues[j]));
		}

		// Use the de Casteljau algorithm to calculate the y value
		for (int r = 1; r <= 3; r++)
		{
			for (int i = 0; i <= 3 - r; i++)
			{
				float t = (x - xValues[i]) / (xValues[i + r] - xValues[i]);
				bezierCurve[i].first = (1 - t) * bezierCurve[i].first + t * bezierCurve[i + 1].first;
				bezierCurve[i].second = (1 - t) * bezierCurve[i].second + t * bezierCurve[i + 1].second;
			}
		}

		return bezierCurve[0].second;
	}




	// Function that returns the y value of a linear interpolation at a given x position
	float getYValueAtXLinear(const std::vector<float> &xValues, const std::vector<float> &yValues, float x)
	{
		// Make sure that the vectors have the same size
		if (xValues.size() != yValues.size())
		{
			throw std::invalid_argument("xValues and yValues vectors must have the same size");
		}
		// Number of control points
		int n = xValues.size();
		// Find the index of the control point before and after x
		int i = 0;
		while (i < n - 1 && xValues[i + 1] <= x)
		{
			i++;
		}

		// Calculate the linear interpolation parameter t
		float t = (x - xValues[i]) / (xValues[i + 1] - xValues[i]);

		// Calculate the y value using the linear interpolation equation
		float y = yValues[i] + t * (yValues[i + 1] - yValues[i]);

		return y;
	}

	float getYValueAtXCubic(std::vector<float> x, std::vector<float> y, float x_target)
	{
		// Check if the target x value is out of range
		if (x_target < x.front() || x_target > x.back())
		{
			return 0;
		}

		// Find the four closest x values
		int idx = 0;
		while (x_target > x[idx + 1])
		{
			idx++;
		}
		// Handle the edge case where idx is the last point.
		if (idx >= x.size() - 2)
		{
			idx = x.size() - 2;
		}

		// Interpolate the y value at the target x
		float x0 = x[idx - 1], y0 = y[idx - 1];
		float x1 = x[idx], y1 = y[idx];
		float x2 = x[idx + 1], y2 = y[idx + 1];
		float x3 = x[idx + 2], y3 = y[idx + 2];

		float t = (x_target - x1) / (x2 - x1);
		float a = y3 - y2 - y0 + y1;
		float b = y0 - y1 - a;
		float c = y2 - y0;
		float d = y1;
		float y_target = a * pow(t, 3) + b * pow(t, 2) + c * t + d;
		return y_target;
	}

	/**

		@brief Function that adjusts the x values of a control points and its neighbours in a Catmull-Rom spline curve.
		@author Assistant (written by OpenAI)
		@param xValues: Vector of x values of control points
		@param xindex: Index of the control point whose x value is being adjusted
		@param newx: The new x value for the control point
		@param repulsion: The degree of repulsion to apply to the neighboring control points
		@returns None
		*/
	float AdjustXValues(std::vector<float> &xValues, int xindex, float newx, float repulsion)
	{
		if (xindex <= 0 || xindex >= xValues.size() - 1)
		{
			return xValues[xindex];
		}
		float dx = newx - xValues[xindex];
		xValues[xindex] = newx;
		for (int i = 1; i <= xindex; i++)
		{
			float d = static_cast<float>(i);
			xValues[xindex - i] += dx / pow(d, repulsion);
		}
		for (int i = 1; i < xValues.size() - xindex; i++)
		{
			float d = static_cast<float>(i);
			xValues[xindex + i] += dx / pow(d, repulsion);
		}
		return xValues[xindex];
	}

#include <vector>
#include <cmath>

	// Function that returns the y value of a Catmull-Rom spline at a given x position
	// xValues and yValues are the x and y coordinates of the control points
	// x is the x position at which to calculate the y value
	// tension is the tension parameter, where 0 <= tension <= 1
	float getYValueAtXCatmullRomTension(const std::vector<float> &xValues,
										const std::vector<float> &yValues,
										float x,
										float tension)
	{
		// Find the four control points that surround x
		int n = xValues.size();
		int i = 0;
		while (i < n - 1 && xValues[i + 1] <= x)
		{
			++i;
		}

		// Calculate the coefficients of the cubic equation
		float x0 = xValues[i], x1 = xValues[i + 1];
		float y0 = yValues[i], y1 = yValues[i + 1];
		float t0 = (x1 - x) / (x1 - x0);
		float t1 = 1.0f - t0;
		float t2 = t0 * t0;
		float t3 = t2 * t0;
		float h1 = 2.0f * t3 - 3.0f * t2 + 1.0f;
		float h2 = -2.0f * t3 + 3.0f * t2;
		float h3 = t3 - 2.0f * t2 + t0;
		float h4 = t3 - t2;

		// Get the surrounding control points
		float p1 = i > 0 ? yValues[i - 1] : y0;
		float p2 = y0;
		float p3 = y1;
		float p4 = (i + 2 < n) ? yValues[i + 2] : y1;

		// Get the difference between the surrounding control points
		float d1 = (p2 - p1) * tension;
		float d2 = (p3 - p2) * tension;
		float d3 = (p4 - p3) * tension;

		// Calculate the y value at x
		float r = h1 * p2 + h2 * p3 + h3 * d1 + h4 * d2;
		DEBUG("%f, %f", r, tension);
		return r;
	}

	float getYforX(float tx, int algo)
	{
		float sy = 0;
		float v;
		switch (algo)
		{
		case 0:
			sy = getYValueAtXLinear(_xpos, _ypos, tx);
			break;
		case 1:
			sy = getYValueAtXCubic(_xpos, _ypos, tx);
			break;
		case 2:
			sy = getYValueAtXcatmullRomSpline1(_xpos, _ypos, tx, _tension);
			break;
		case 3:
			sy = weighted_average(getYValueAtXLinear(_xpos, _ypos, tx), getYValueAtXcatmullRomSpline(_xpos, _ypos, tx, 1), _tension);
			break;
		case 4:
			v = weighted_average(getYValueAtXLinear(_xpos, _ypos, tx), getYValueAtXcatmullRomSpline(_xpos, _ypos, tx, 1), _tension);
			sy = _res * round(v / _res);
			break;
		case 5:
			// _tension= 2*_tension - 1;
			sy = getYValueAtXcatmullRomSpline3(_xpos, _ypos, tx, _tension);
			break;
		case 6:
			sy = getYValueAtXCatmullRomTension(_xpos, _ypos, tx, _tension);
			break;
		case 7:
			sy = getYValueAtXBezierCasteljau(_xpos, _ypos, tx);
			break;
		default:
			sy = getYValueAtXLinear(_xpos, _ypos, tx);
			break;
		}
		return sy;
	}

	void process(const ProcessArgs &args) override
	{

		if (cv_priority.process())
		{
			_algo = params[P_ALGO].getValue();
			_tension = params[P_TENSION].getValue();
			_res = clamp(params[P_RES].getValue() * _resMax, _resMin, _resMax);

			bool changed = false;
			for (int i = 0; i < NUM_POINTS; i++)
			{
				if(inputs[I_PCV+i].isConnected()){
					_y[i]=inputs[I_PCV+i].getVoltage() / _cvScale;
				} else {
					_y[i] = params[P_Y + i].getValue();
				}
				_x[i] = params[P_X + i].getValue();
				_xpos[i] = _x[i];
				_ypos[i] = _y[i];

				if (_x[i] != _xold[i])
				{
					changed = true;
				}
			}
		}
		float tx = inputs[I_CV].getVoltage();
		tx = clamp(tx, 0.0f, 1.0f);
		float ty = getYforX(tx, _tension);
		outputs[O_CV].setVoltage(ty);
	}
};

struct SplineDisplay : LedDisplay
{
	Spline *module;
	void drawLayer(const DrawArgs &args, int layer) override
	{
		if (!module)
			return;
		float w = 80 - 10;
		float h = 40;
		int size = 2;

		if (layer == 1)
		{
			for (int i = 0; i < NUM_POINTS; i++)
			{
				float x = mm2px(module->_x[i] * (w - size * 2) + size);
				float y = mm2px(module->_y[i] * (h - size * 2) + size);
				nvgBeginPath(args.vg);
				nvgCircle(args.vg, x, y, size);
				nvgFillColor(args.vg, SCHEME_ORANGE);
				nvgFill(args.vg);
				// nvgLineCap(args.vg, NVG_ROUND);
				// nvgMiterLimit(args.vg, 2.f);
				// nvgStrokeWidth(args.vg, 1.5f);
				// nvgStrokeColor(args.vg, SCHEME_ORANGE);
				// nvgStroke(args.vg);

				nvgClosePath(args.vg);
			}

			if (module->_render)
			{
				float steps = module->_res;
				float lastx = -1;
				float lasty = -1;
				for (float i = 0; i <= 1; i += 1.0 / steps)
				{
					float tx = float(i);
					float sy = module->getYforX(tx, module->_algo);

					// DEBUG("%d, %f", module->_algo, sy);
					float x = mm2px(i * (w - size * 2) + size);
					float y = mm2px(sy * (h - size * 2) + size);
					nvgBeginPath(args.vg);
					nvgCircle(args.vg, x, y, 1);
					nvgFillColor(args.vg, SCHEME_YELLOW);
					nvgFill(args.vg);
					nvgClosePath(args.vg);

					if (i > 0)
					{
						nvgStrokeColor(args.vg, SCHEME_LIGHT_GRAY);
						nvgStrokeWidth(args.vg, 0.5);
						nvgBeginPath(args.vg);
						nvgMoveTo(args.vg, x, y);

						nvgLineTo(args.vg, x, lasty);
						nvgLineTo(args.vg, lastx, lasty);

						nvgStroke(args.vg);
					}

					lastx = x;
					lasty = y;
				}
			}
		}
		LedDisplay::drawLayer(args, layer);
	}
};

struct SplineWidget : ModuleWidget
{
	SplineWidget(Spline *module)
	{
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Spline.svg")));
		float width = 81.28;
		float yOffset = 55;
		float xOffset = 5;
		float sx = 10;
		float sy = 10;
		float x = xOffset;
		float y = yOffset;

		for (int i = 0; i < NUM_POINTS; i++)
		{
			x = xOffset + (i * sx);
			if (i > 0 && i < NUM_POINTS - 1)
			{
				addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Spline::P_X + i));
			}
			addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y + sy)), module, Spline::P_Y + i));
			addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y + sy + sy)), module, Spline::I_PCV + i));
		}
		y += sy + sy + sy;
		x = xOffset;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Spline::P_ALGO));
		x += sx;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Spline::P_TENSION));
		x += sx;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Spline::P_RES));

		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Spline::I_CV));
		x += sx;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Spline::O_CV));
		SplineDisplay *display = createWidget<SplineDisplay>(mm2px(Vec(5.0, 5)));
		display->box.size = mm2px(Vec(width - 10, 40));
		display->module = module;
		addChild(display);
	}
};

Model *modelSpline = createModel<Spline, SplineWidget>("Spline");