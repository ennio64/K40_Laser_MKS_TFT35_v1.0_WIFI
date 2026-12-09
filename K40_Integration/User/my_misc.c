#include "my_misc.h"
#include "stdint.h"
#include <stdbool.h>

long map(long x, long in_min, long in_max, long out_min, long out_max)
{
  return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

int intToString(char* str, int n,int radix)  //将整数表达成字符形态
{
  int i = 0, j = 0, remain = 0;
  int len = 0;
  char tmp = 0;
  char isNegative = 0;

  if (n < 0)
  {
    isNegative = 1;
    n = -n;
  }

  do
  {
    remain = n % radix;
    if (remain > 9)
      str[i] = remain - 10 + 'A';  //为了十六进制，10将表示成A
    else
      str[i] = remain + '0';      //将整数+'0' = 整数对应的ASCII码
    i++;
  } while (n /= radix);

  if (isNegative == 1)
    str[i++] = '-';
  str[i] = '\0';
  len = i;

  for (i--, j = 0; j <= i; j++, i--)  //25%10 = 5,25/10 = 2,2%10 = 2,2/10 = 0，所以str中结果是倒置的，翻转一下
  {
    tmp = str[j];
    str[j] = str[i];
    str[i] = tmp;
  }

  return len;
}

const uint32_t POW_10[] = {
1, 10,100, 1000, 10000, 100000, 1000000, 10000000,
100000000, 1000000000
};

int my_vsprintf(char *buf, const char *fmt, my_va_list args) 
{ 
  char* p; 
  my_va_list p_next_arg = args; 
  uint8_t bit_width[2] = {0, 6};
  uint8_t bit_sel = 0;

  for (p=buf; *fmt; fmt++) 
  { 
    if (*fmt != '%') 
    { 
      *p++ = *fmt; 
      continue; 
    }
    bit_width[0] = 0;
    bit_width[1] = 6;
    bit_sel = 0;
    
    repeat:
    fmt++;     
    if (*fmt >= '0' && *fmt <= '9' && bit_sel < 2)
    {
      bit_width[bit_sel] = *fmt - '0';
      goto repeat;
    }
    switch (*fmt) 
    { 
      case 'd': //十进制整数
      {
        int n = my_va_arg(p_next_arg, int);
        p += intToString(p, n, 10);
        break;
      }
      case 'x': //十六进制整数
      {
        int n = my_va_arg(p_next_arg, int);
        p += intToString(p, n, 16);
        break;
      }
      case 'f': //浮点数
      {
        if((unsigned long)p_next_arg & 0x7)   //可变参 浮点数默认是double类型 保证内存8字节对齐
        {
          p_next_arg = (my_va_list)((unsigned long)p_next_arg + 0x7);
          p_next_arg = (my_va_list)((unsigned long)p_next_arg & 0xFFFFFFF8);
        }
        double f = my_va_arg(p_next_arg, double);  //%f，输出浮点数
        int n = (int)f;

        /*
         * intToString() receives the truncated integer part.
         * For values between -1.0 and 0.0, that part is zero,
         * so intToString() cannot emit the negative sign.
         * Preserve the sign explicitly for negative fractions.
         */
        if(f < 0.0 && n == 0)
          *p++ = '-';

        p += intToString(p, n, 10);
        *p++ = '.';
        
        double d = ABS(f - n) + 0.5/MIN(1000000, POW_10[bit_width[1]]);
        for(int i=0; i < MIN(6, bit_width[1]); i++)
        {
          d *= 10;
          *p++ = (((int)d) % 10) + '0';
        }
        break;
      }
      case 'c': //单个 ASCII 字符
      {
        *p++ = my_va_arg(p_next_arg, int);
        break;
      }
      case 's': //字符串
      {
        char *str = my_va_arg(p_next_arg, char *);
        for (; *str != 0; )
        {
          *p++ = *str++;
        }
        break;
      }
      case '%': //
      {
        *p++ = '%';
        break;
      }
      case '.':
      {
        bit_sel++;
        goto repeat;
      }
      default:
      {
        break;
      }
    } 
  }
  *p++ = 0;
  return (p - buf); 
}

void my_sprintf(char *buf, const char *fmt, ...)
{
  my_va_list ap;
  my_va_start(ap, fmt);
  my_vsprintf(buf, fmt, ap);
  my_va_end(ap);
}


/* Bounded formatter for G-code command construction. Unlike my_vsprintf(),
 * this uses the compiler's standard va_list ABI and never writes past capacity.
 * Supported conversions are the ones used by the firmware command APIs. */
static void boundedPutChar(char *buffer, size_t capacity, size_t *length, char value)
{
  if(*length + 1U < capacity)
    buffer[*length] = value;
  (*length)++;
}

static void boundedPutUnsigned(char *buffer, size_t capacity, size_t *length,
                               unsigned long long value, unsigned int radix)
{
  char digits[24];
  unsigned int count = 0U;
  do
  {
    unsigned int digit = (unsigned int)(value % radix);
    digits[count++] = (char)(digit < 10U ? ('0' + digit) : ('A' + digit - 10U));
    value /= radix;
  } while(value != 0ULL && count < sizeof(digits));

  while(count > 0U)
    boundedPutChar(buffer, capacity, length, digits[--count]);
}

int my_vsnprintf(char *buffer, size_t capacity, const char *format, va_list arguments)
{
  va_list args;
  size_t length = 0U;
  const char *cursor;

  if(buffer == NULL || capacity == 0U || format == NULL)
    return -1;

  va_copy(args, arguments);
  for(cursor = format; *cursor != '\0'; cursor++)
  {
    unsigned int precision = 6U;
    bool precisionSpecified = false;

    if(*cursor != '%')
    {
      boundedPutChar(buffer, capacity, &length, *cursor);
      continue;
    }

    cursor++;
    if(*cursor == '\0')
      break;

    if(*cursor == '.')
    {
      precisionSpecified = true;
      precision = 0U;
      cursor++;
      while(*cursor >= '0' && *cursor <= '9')
      {
        if(precision < 6U)
          precision = precision * 10U + (unsigned int)(*cursor - '0');
        cursor++;
      }
      if(precision > 6U)
        precision = 6U;
      if(*cursor == '\0')
        break;
    }

    switch(*cursor)
    {
      case '%':
        boundedPutChar(buffer, capacity, &length, '%');
        break;
      case 'c':
        boundedPutChar(buffer, capacity, &length, (char)va_arg(args, int));
        break;
      case 's':
      {
        const char *string = va_arg(args, const char *);
        if(string == NULL)
          string = "(null)";
        while(*string != '\0')
          boundedPutChar(buffer, capacity, &length, *string++);
        break;
      }
      case 'd':
      case 'i':
      {
        int value = va_arg(args, int);
        unsigned long long magnitude;
        if(value < 0)
        {
          boundedPutChar(buffer, capacity, &length, '-');
          magnitude = (unsigned long long)(-(long long)value);
        }
        else
          magnitude = (unsigned long long)value;
        boundedPutUnsigned(buffer, capacity, &length, magnitude, 10U);
        break;
      }
      case 'u':
        boundedPutUnsigned(buffer, capacity, &length,
                           (unsigned long long)va_arg(args, unsigned int), 10U);
        break;
      case 'x':
        boundedPutUnsigned(buffer, capacity, &length,
                           (unsigned long long)va_arg(args, unsigned int), 16U);
        break;
      case 'f':
      {
        double value = va_arg(args, double);
        double absoluteValue;
        unsigned long long scale = 1ULL;
        unsigned long long scaled;
        unsigned int i;
        unsigned int decimals = precisionSpecified ? precision : 6U;

        if(value != value || value > 1000000000.0 || value < -1000000000.0)
        {
          va_end(args);
          buffer[(length < capacity) ? length : (capacity - 1U)] = '\0';
          return -1;
        }
        for(i = 0U; i < decimals; i++)
          scale *= 10ULL;
        absoluteValue = (value < 0.0) ? -value : value;
        scaled = (unsigned long long)(absoluteValue * (double)scale + 0.5);

        if(value < 0.0)
          boundedPutChar(buffer, capacity, &length, '-');
        boundedPutUnsigned(buffer, capacity, &length, scaled / scale, 10U);
        if(decimals > 0U)
        {
          boundedPutChar(buffer, capacity, &length, '.');
          {
            unsigned long long fraction = scaled % scale;
            unsigned long long divisor = scale / 10ULL;
            for(i = 0U; i < decimals; i++)
            {
              boundedPutChar(buffer, capacity, &length,
                             (char)('0' + ((fraction / divisor) % 10ULL)));
              divisor /= 10ULL;
              if(divisor == 0ULL)
                divisor = 1ULL;
            }
          }
        }
        break;
      }
      default:
        /* Unknown conversion: preserve it literally instead of consuming an
         * argument with an unknown type. */
        boundedPutChar(buffer, capacity, &length, '%');
        boundedPutChar(buffer, capacity, &length, *cursor);
        break;
    }
  }

  va_end(args);
  buffer[(length < capacity) ? length : (capacity - 1U)] = '\0';
  if(length > 0x7FFFFFFFUL)
    return -1;
  return (int)length;
}
